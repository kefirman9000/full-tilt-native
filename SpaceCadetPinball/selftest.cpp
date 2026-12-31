#include "pch.h"
#include "selftest.h"

#include "maths.h"
#include "pb.h"
#include "TBall.h"
#include "TFlipper.h"
#include "TFlipperEdge.h"
#include "TPinballTable.h"
#include "winmain.h"
#include "TLine.h"
#include "TCircle.h"
#include "TWall.h"
#include "TTableLayer.h"
#include "TBumper.h"
#include "TBlocker.h"
#include "TPopupTarget.h"
#include "TSoloTarget.h"
#include "TKickback.h"
#include <map>
#include <typeinfo>

namespace
{
	float Seconds = 0.0f; // 0 = off
	float BallLimit = 240.0f;
	float Elapsed = 0.0f;
	int ExitCodeValue = 0;
	bool Finished = false;

	int Games = 0, Balls = 0, Launches = 0;
	float BallTime = 0.0f, LongestBall = 0.0f;
	bool BallInPlay = false;
	std::string Failure;

	// Plunger: wait, pull for a random time, release
	float PlungerWait = 0.0f, PlungerHold = -1.0f;
	// Flippers: hold time left and cool-down per side (0 left, 1 right)
	float FlipHold[2]{}, FlipCool[2]{};
	float GameOverWait = 0.0f;
	float StillTime = 0.0f;
	vector2 StillPos{};

	float distance(const vector2& a, const vector2& b)
	{
		return std::sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y));
	}

	bool ball_near(const std::vector<TFlipper*>& flippers, TPinballTable* table)
	{
		for (auto flipper : flippers)
		{
			auto edge = flipper->FlipperEdge;
			if (!edge)
				continue;
			auto reach = distance(edge->RotOrigin, edge->T1Src) + edge->CircleT1Radius;
			for (auto ball : table->BallList)
				if (ball->ActiveFlag && distance(ball->Position, edge->RotOrigin) < reach + ball->Radius * 3.0f)
					return true;
		}
		return false;
	}

	void finish(const std::string& failure)
	{
		if (Finished)
			return;
		Finished = true;
		if (!failure.empty())
			Failure = failure;
		ExitCodeValue = Failure.empty() ? 0 : 1;
		char line[512];
		snprintf(line, sizeof line,
		         "SELFTEST table=%s seconds=%.0f games=%d balls=%d launches=%d longest_ball=%.1f result=%s%s%s\n",
		         pb::DatFileName.c_str(), Elapsed, Games, Balls, Launches, LongestBall,
		         Failure.empty() ? "PASS" : "FAIL", Failure.empty() ? "" : " reason=", Failure.c_str());
		printf("%s", line);
		fprintf(stderr, "%s", line);
		fflush(stdout);
		SDL_Event quit{SDL_QUIT};
		SDL_PushEvent(&quit);
	}
}

// FT2_SWEEP=1 (development, with --selftest): instead of flipping, every ball that comes down to the flippers is
// fired again from a flipper tip in a random direction and at a random speed, so every shot on the table gets
// tried. Each shot's path (the parts the ball hit, layer changes) and every problem found on the way go to stderr:
//   SWEEP shot N ... end=REASON path=a>b>[m2]>c
//   SWEEP issue KIND x y mask M shot N detail
// KIND: tunnel (the ball went through a solid wall of its layer), post (inside a post), stuck (a free ball that
// stayed within 3 ball widths for 6 s), held (a part held the ball 20 s), net/left (see check_escaped_balls).
namespace sweep
{
	struct Track
	{
		vector2 Prev{};
		int PrevMask = -1;
		bool PrevFree = false;
		bool Fired = false;
		vector2 WinStart{};
		float WinTime = 0.0f;
		float HeldTime = 0.0f;
		float Age = 0.0f;
		bool Away = false;
		bool HeldReported = false;
		int Shot = 0;
		vector2 From{};
		float Angle = 0.0f, Speed = 0.0f;
		std::string Path;
		std::string LastHit;
		int Tokens = 0;
		std::vector<void*> InsidePosts;
		std::vector<vector3> Recent; // ring of the last positions (z = layer mask)
		size_t RecentAt = 0;
	};
	int IssueCount = 0;
	std::map<TBall*, Track> Tracks;
	int ShotCount = 0;
	int PlayMask = 1; // the main playfield's layer: the ball's layer when it first comes down to the flippers
	bool On()
	{
		static int on = -1;
		if (on < 0)
			on = getenv("FT2_SWEEP") ? 1 : 0;
		return on == 1;
	}

	void add_token(Track& t, const std::string& token)
	{
		if (t.Tokens >= 60 || token == t.LastHit)
			return;
		t.LastHit = token;
		if (!t.Path.empty())
			t.Path += ">";
		t.Path += token;
		t.Tokens++;
	}

	bool solid(TEdgeSegment* edge)
	{
		auto comp = edge->CollisionComponent;
		if (!comp || !comp->ActiveFlag || (edge->ActiveFlagPtr && !*edge->ActiveFlagPtr))
			return false;
		return dynamic_cast<TWall*>(comp) || dynamic_cast<TTableLayer*>(comp) || dynamic_cast<TBumper*>(comp) ||
			dynamic_cast<TBlocker*>(comp) || dynamic_cast<TPopupTarget*>(comp) || dynamic_cast<TSoloTarget*>(comp) ||
			dynamic_cast<TKickback*>(comp);
	}

	const char* name(TEdgeSegment* edge)
	{
		auto comp = edge ? edge->CollisionComponent : nullptr;
		if (comp && comp->GroupName)
			return comp->GroupName;
		return dynamic_cast<TTableLayer*>(comp) ? "table" : "?";
	}

	void issue(const char* kind, TBall* ball, Track& t, const std::string& detail)
	{
		IssueCount++;
		fprintf(stderr, "SWEEP issue %s %.2f %.2f mask %d shot %d #%d %s | path=%s\n", kind, ball->Position.X,
		        ball->Position.Y, ball->CollisionMask, t.Shot, IssueCount, detail.c_str(), t.Path.c_str());
		// FT2_SWEEP_TRACES=dir: the ball's last positions before the problem, one file per problem
		if (getenv("FT2_SWEEP_TRACES") && IssueCount <= 400)
		{
			auto file = std::string(getenv("FT2_SWEEP_TRACES")) + "/" + std::to_string(IssueCount) + "_" + kind + ".txt";
			if (auto f = fopen(file.c_str(), "w"))
			{
				auto n = t.Recent.size();
				for (size_t i = 0; i < n; i++)
				{
					auto& q = t.Recent[(t.RecentAt + i) % n];
					fprintf(f, "%.3f %.3f %d\n", q.X, q.Y, static_cast<int>(q.Z));
				}
				fclose(f);
			}
		}
	}

	void end_shot(Track& t, const char* reason)
	{
		if (t.Shot)
			fprintf(stderr, "SWEEP shot %d from %.2f %.2f ang %.0f spd %.0f end=%s path=%s\n", t.Shot, t.From.X,
			        t.From.Y, t.Angle, t.Speed, reason, t.Path.c_str());
		t.Shot = 0;
		t.Path.clear();
		t.LastHit.clear();
		t.Tokens = 0;
	}


	// Ball states seen in play (sampled every 0.25 s), for drops on ramps and raised layers
	struct State
	{
		vector3 Position;
		int Mask, Flag;
		vector3 Offset;
		vector2 Force;
	};
	std::vector<State> Pool;
	int PoolSeen = 0;

	void remember(TBall* ball)
	{
		State st{ball->Position, ball->CollisionMask, ball->CollisionFlag, ball->CollisionOffset, ball->RampFieldForce};
		PoolSeen++;
		if (Pool.size() < 6000)
			Pool.push_back(st);
		else
			Pool[std::rand() % Pool.size()] = st;
	}

	// Clear of every line of the layer by more than a ball radius, and walled in on all sides (rays in 12
	// directions all meet a wall facing the spot), so the spot is inside a part of the table a ball can be
	TTableLayer* table_layer(TPinballTable* table)
	{
		for (auto component : table->ComponentList)
			if (auto layer = dynamic_cast<TTableLayer*>(component))
				return layer;
		return nullptr;
	}

	bool good_spot(TPinballTable* table, vector2 p, int mask, float r)
	{
		bool hit[12]{};
		for (auto part : table->ComponentList)
		{
			auto comp = dynamic_cast<TCollisionComponent*>(part);
			if (!comp)
				continue;
			for (auto edge : comp->EdgeList)
			{
				if (!(edge->CollisionGroup & mask) || (edge->ActiveFlagPtr && !*edge->ActiveFlagPtr))
					continue;
				if (auto circle = dynamic_cast<TCircle*>(edge))
				{
					auto cx = circle->Circle.Center.X - p.X, cy = circle->Circle.Center.Y - p.Y;
					auto rad = std::sqrt(circle->Circle.RadiusSq) + r * 0.2f;
					if (cx * cx + cy * cy < rad * rad)
						return false;
					continue;
				}
				auto line = dynamic_cast<TLine*>(edge);
				if (!line)
					continue;
				auto dx = line->X1 - line->X0, dy = line->Y1 - line->Y0;
				auto len2 = dx * dx + dy * dy;
				auto u = len2 > 0.0f ? ((p.X - line->X0) * dx + (p.Y - line->Y0) * dy) / len2 : 0.0f;
				u = std::max(0.0f, std::min(1.0f, u));
				auto ex = line->X0 + u * dx - p.X, ey = line->Y0 + u * dy - p.Y;
				if (ex * ex + ey * ey < r * r * 0.5f)
					return false;
				if (!solid(edge))
					continue;
				for (int i = 0; i < 12; i++)
				{
					if (hit[i])
						continue;
					ray_type ray{};
					ray.Origin = p;
					ray.Direction = {std::cos(i * 0.5235988f), std::sin(i * 0.5235988f)};
					ray.MaxDistance = 1000.0f;
					ray.MinDistance = 0.0f;
					if (maths::ray_intersect_line(ray, line->Line) < 1e8f)
						hit[i] = true;
				}
			}
		}
		for (bool h : hit)
			if (!h)
				return false;
		return true;
	}

	const char* drop(TPinballTable* table, TBall* ball)
	{
		auto r = ball->Radius;
		auto layer = table_layer(table);
		if (!layer)
			return nullptr;
		bool fromPool = !Pool.empty() && RandFloat() < 0.5f;
		for (int attempt = 0; attempt < 60; attempt++)
		{
			State st{};
			if (fromPool)
			{
				st = Pool[std::rand() % Pool.size()];
				st.Position.X += (RandFloat() - 0.5f) * 2.0f * r;
				st.Position.Y += (RandFloat() - 0.5f) * 2.0f * r;
			}
			else
			{
				st.Position = {layer->XMin + RandFloat() * (layer->XMax - layer->XMin),
				               layer->YMin + RandFloat() * (layer->YMax - layer->YMin), r};
				st.Mask = PlayMask;
				st.Flag = 0;
			}
			if (!good_spot(table, {st.Position.X, st.Position.Y}, st.Mask, r))
				continue;
			ball->Position = st.Position;
			ball->CollisionMask = st.Mask;
			ball->CollisionFlag = st.Flag;
			ball->CollisionOffset = st.Offset;
			ball->RampFieldForce = st.Force;
			auto a = RandFloat() * 6.2831853f;
			ball->Direction = {std::cos(a), std::sin(a), 0};
			ball->Speed = pb::BallMaxSpeed * RandFloat() * 0.5f;
			return fromPool ? "pooldrop" : "drop";
		}
		return nullptr;
	}

	void fire(TPinballTable* table, TBall* ball, Track& t, const char* reason)
	{
		end_shot(t, reason);
		// Two shots in five from a flipper, the rest dropped somewhere on the table
		if (RandFloat() < 0.6f)
			if (auto kind = drop(table, ball))
			{
				t.Shot = ++ShotCount;
				t.From = {ball->Position.X, ball->Position.Y};
				t.Angle = std::atan2(ball->Direction.Y, ball->Direction.X) * 57.29578f;
				t.Speed = ball->Speed / ball->Radius;
				t.Fired = true;
				t.WinStart = t.From;
				t.WinTime = 0.0f;
				t.Age = 0.0f;
				t.Away = false;
				t.Path = std::string(kind) + "@m" + std::to_string(ball->CollisionMask);
				t.Tokens = 1;
				return;
			}
		if (table->FlipperList.empty())
			return;
		auto flipper = table->FlipperList[std::rand() % table->FlipperList.size()];
		auto edge = flipper->FlipperEdge;
		if (!edge)
			return;
		auto layer = static_cast<TTableLayer*>(nullptr);
		for (auto component : table->ComponentList)
			if ((layer = dynamic_cast<TTableLayer*>(component)) != nullptr)
				break;
		auto centerY = layer ? (layer->YMin + layer->YMax) * 0.5f : 0.0f;
		auto upY = centerY < edge->RotOrigin.Y ? -1.0f : 1.0f;
		auto r = ball->Radius;
		vector2 from{edge->RotOrigin.X + 0.7f * (edge->T1Src.X - edge->RotOrigin.X),
		             edge->RotOrigin.Y + 0.7f * (edge->T1Src.Y - edge->RotOrigin.Y) + upY * 3.0f * r};
		auto angle = (RandFloat() * 150.0f - 75.0f);
		auto rad = angle * 3.14159265f / 180.0f;
		auto speed = pb::BallMaxSpeed * (0.15f + RandFloat() * 0.7f);
		ball->Position = {from.X, from.Y, r};
		ball->Direction = {std::sin(rad), upY * std::cos(rad), 0};
		ball->Speed = speed;
		ball->CollisionFlag = 0;
		ball->CollisionMask = PlayMask;
		t.Shot = ++ShotCount;
		t.From = from;
		t.Angle = angle;
		t.Speed = speed / r;
		t.Fired = true;
		t.WinStart = from;
		t.WinTime = 0.0f;
		t.Age = 0.0f;
		t.Away = false;
	}

	bool near_flippers(TPinballTable* table, TBall* ball)
	{
		for (auto flipper : table->FlipperList)
		{
			auto edge = flipper->FlipperEdge;
			if (!edge)
				continue;
			auto dx = edge->T1Src.X - edge->RotOrigin.X, dy = edge->T1Src.Y - edge->RotOrigin.Y;
			auto reach = std::sqrt(dx * dx + dy * dy) + edge->CircleT1Radius + ball->Radius * 2.0f;
			auto px = ball->Position.X - edge->RotOrigin.X, py = ball->Position.Y - edge->RotOrigin.Y;
			if (px * px + py * py < reach * reach)
				return true;
		}
		return false;
	}

	void check_walls(TPinballTable* table, TBall* ball, Track& t)
	{
		auto& p = ball->Position;
		auto r = ball->Radius;
		std::vector<void*> inside;
		for (auto part : table->ComponentList)
		{
			auto comp = dynamic_cast<TCollisionComponent*>(part);
			if (!comp)
				continue;
			for (auto edge : comp->EdgeList)
			{
				if (!(edge->CollisionGroup & ball->CollisionMask) || !solid(edge))
					continue;
				if (auto line = dynamic_cast<TLine*>(edge))
				{
					auto dx = line->X1 - line->X0, dy = line->Y1 - line->Y0;
					auto len = std::sqrt(dx * dx + dy * dy);
					if (len < 1e-6f)
						continue;
					auto nx = dy / len, ny = -dx / len; // the side a ball hits it from
					auto before = (t.Prev.X - line->X0) * nx + (t.Prev.Y - line->Y0) * ny;
					auto after = (p.X - line->X0) * nx + (p.Y - line->Y0) * ny;
					if (before < -0.1f * r || after > -0.6f * r)
						continue;
					auto f = before / (before - after);
					auto ix = t.Prev.X + f * (p.X - t.Prev.X), iy = t.Prev.Y + f * (p.Y - t.Prev.Y);
					auto u = ((ix - line->X0) * dx + (iy - line->Y0) * dy) / (len * len);
					if (u < 0.03f || u > 0.97f)
						continue;
					char detail[160];
					snprintf(detail, sizeof detail, "wall %s (%.2f,%.2f)-(%.2f,%.2f) speed %.0f", name(edge), line->X0,
					         line->Y0, line->X1, line->Y1, ball->Speed / r);
					issue("tunnel", ball, t, detail);
				}
				else if (auto circle = dynamic_cast<TCircle*>(edge))
				{
					auto cx = circle->Circle.Center.X - p.X, cy = circle->Circle.Center.Y - p.Y;
					auto rad = std::sqrt(circle->Circle.RadiusSq);
					if (rad > r * 1.5f && cx * cx + cy * cy < (rad - r) * (rad - r))
					{
						inside.push_back(edge);
						if (std::find(t.InsidePosts.begin(), t.InsidePosts.end(), edge) == t.InsidePosts.end())
						{
							char detail[128];
							snprintf(detail, sizeof detail, "post %s at %.2f,%.2f radius %.2f", name(edge),
							         circle->Circle.Center.X, circle->Circle.Center.Y, rad);
							issue("post", ball, t, detail);
						}
					}
				}
			}
		}
		t.InsidePosts = inside;
	}

	bool at_plunger(TPinballTable* table, TBall* ball)
	{
		auto& p = ball->Position;
		auto& q = table->PlungerPosition;
		return std::fabs(p.X - q.X) < ball->Radius * 2.0f && std::fabs(p.Y - q.Y) < ball->Radius * 15.0f;
	}

	// FT2_EDGEDUMP=file: every wall, line and circle of the table, once
	void dump_edges(TPinballTable* table)
	{
		static bool done = false;
		if (done || !getenv("FT2_EDGEDUMP"))
			return;
		done = true;
		auto f = fopen(getenv("FT2_EDGEDUMP"), "w");
		if (!f)
			return;
		for (auto part : table->ComponentList)
		{
			auto comp = dynamic_cast<TCollisionComponent*>(part);
			if (!comp)
				continue;
			for (auto edge : comp->EdgeList)
			{
				auto cls = typeid(*comp).name();
				if (auto line = dynamic_cast<TLine*>(edge))
					fprintf(f, "L %s %s %u %d %f %f %f %f\n", comp->GroupName ? comp->GroupName : "-", cls,
					        edge->CollisionGroup, solid(edge), line->X0, line->Y0, line->X1, line->Y1);
				else if (auto circle = dynamic_cast<TCircle*>(edge))
					fprintf(f, "C %s %s %u %d %f %f %f\n", comp->GroupName ? comp->GroupName : "-", cls,
					        edge->CollisionGroup, solid(edge), circle->Circle.Center.X, circle->Circle.Center.Y,
					        std::sqrt(circle->Circle.RadiusSq));
			}
		}
		if (auto layer = table_layer(table))
			fprintf(f, "B %f %f %f %f\n", layer->XMin, layer->YMin, layer->XMax, layer->YMax);
		fclose(f);
	}

	void frame(TPinballTable* table, float dt)
	{
		dump_edges(table);
		// FT2_TRACEPTS=file: every ball's position and layer, every update
		static FILE* tracePts = getenv("FT2_TRACEPTS") ? fopen(getenv("FT2_TRACEPTS"), "w") : nullptr;
		if (tracePts)
			for (auto ball : table->BallList)
				if (ball->ActiveFlag)
					fprintf(tracePts, "%.3f %.3f %d %.2f %d\n", ball->Position.X, ball->Position.Y,
					        ball->CollisionMask, ball->Position.Z, ShotCount);
		if (!On())
			return;
		int active = 0;
		for (auto ball : table->BallList)
			if (ball->ActiveFlag && !ball->HasGroupFlag)
				active++;
		for (auto ball : table->BallList)
		{
			if (ball->HasGroupFlag)
				continue;
			auto& t = Tracks[ball];
			if (!ball->ActiveFlag)
			{
				if (t.Shot)
					end_shot(t, "drain");
				t.PrevMask = -1;
				continue;
			}
			bool isFree = !ball->CollisionComp;
			auto r = ball->Radius;
			{
				vector3 q{ball->Position.X, ball->Position.Y, static_cast<float>(ball->CollisionMask)};
				if (t.Recent.size() < 3000)
					t.Recent.push_back(q);
				else
				{
					t.Recent[t.RecentAt] = q;
					t.RecentAt = (t.RecentAt + 1) % t.Recent.size();
				}
			}
			vector2 pos{ball->Position.X, ball->Position.Y};
			if (t.PrevMask >= 0 && t.PrevMask != ball->CollisionMask)
				add_token(t, "[m" + std::to_string(ball->CollisionMask) + "]");
			if (isFree && t.PrevFree && !t.Fired && t.PrevMask == ball->CollisionMask)
			{
				auto mx = pos.X - t.Prev.X, my = pos.Y - t.Prev.Y;
				if (mx * mx + my * my < (pb::BallMaxSpeed * dt * 2.0f + r) * (pb::BallMaxSpeed * dt * 2.0f + r))
					check_walls(table, ball, t);
			}
			t.Fired = false;

			if (!isFree)
			{
				t.HeldTime += dt;
				t.WinTime = 0.0f;
				t.WinStart = pos;
				if (t.HeldTime > 20.0f && !t.HeldReported)
				{
					t.HeldReported = true;
					issue("held", ball, t, std::string("by ") + (ball->CollisionComp->GroupName ? ball->CollisionComp->GroupName : "?"));
				}
			}
			else
			{
				t.HeldTime = 0.0f;
				t.HeldReported = false;
				auto wx = pos.X - t.WinStart.X, wy = pos.Y - t.WinStart.Y;
				if (wx * wx + wy * wy > 9.0f * r * r || at_plunger(table, ball))
				{
					t.WinStart = pos;
					t.WinTime = 0.0f;
				}
				else
				{
					t.WinTime += dt;
					if (t.WinTime > 6.0f)
					{
						char detail[64];
						snprintf(detail, sizeof detail, "speed %.1f z %.2f", ball->Speed / r, ball->Position.Z);
						issue("stuck", ball, t, detail);
						t.WinTime = -1e9f; // once per stop
						if (active == 1)
							fire(table, ball, t, "stuck");
					}
				}
				t.Age += dt;
				static float sample = 0.0f;
				sample += dt;
				if (sample > 0.25f && t.Shot)
				{
					sample = 0.0f;
					remember(ball);
				}
				bool near = ball->Position.Z < r * 2.0f && near_flippers(table, ball);
				if (!near && t.Age > 0.3f)
					t.Away = true;
				if (t.Shot && !t.Fired && t.Away && near)
					fire(table, ball, t, "flippers");
				else if (!t.Shot && near)
				{
					PlayMask = ball->CollisionMask;
					fire(table, ball, t, "start");
				}
			}
			t.Prev = pos;
			t.PrevMask = ball->CollisionMask;
			t.PrevFree = isFree;
		}
	}
}

void selftest::OnHit(TBall* ball, TEdgeSegment* edge)
{
	static bool hitLog = getenv("FT2_HITLOG") != nullptr;
	if (hitLog)
	{
		auto line = dynamic_cast<TLine*>(edge);
		fprintf(stderr, "HIT %.3f %.3f mask %d dir %.2f %.2f speed %.1f %s %s", ball->Position.X, ball->Position.Y,
		        ball->CollisionMask, ball->Direction.X, ball->Direction.Y, ball->Speed, sweep::name(edge),
		        line ? "line" : "other");
		if (line)
			fprintf(stderr, " (%.2f,%.2f)-(%.2f,%.2f)", line->X0, line->Y0, line->X1, line->Y1);
		fprintf(stderr, "\n");
	}
	if (!sweep::On())
		return;
	auto it = sweep::Tracks.find(ball);
	if (it != sweep::Tracks.end())
		sweep::add_token(it->second, sweep::name(edge));
}

void selftest::Note(TBall* ball, const char* what)
{
	if (!sweep::On())
		return;
	auto& t = sweep::Tracks[ball];
	sweep::issue(what, ball, t, "");
	sweep::add_token(t, what);
}

int selftest::Speed()
{
	static int speed = -1;
	if (speed < 0)
		speed = Active() && getenv("FT2_FAST") ? std::max(1, atoi(getenv("FT2_FAST"))) : 1;
	return speed;
}

bool selftest::Active()
{
	return Seconds > 0.0f;
}

void selftest::Parse(const std::string& commandLine)
{
	auto pos = commandLine.find("--selftest ");
	if (pos != std::string::npos)
		Seconds = static_cast<float>(atof(commandLine.c_str() + pos + 11));
	pos = commandLine.find("--selftest-ball-limit ");
	if (pos != std::string::npos)
		BallLimit = static_cast<float>(atof(commandLine.c_str() + pos + 22));
}

int selftest::ExitCode()
{
	return ExitCodeValue;
}

void selftest::Frame(float dtMilliSec)
{
	auto table = pb::MainTable;
	if (!Active() || Finished || !table)
		return;
	auto dt = dtMilliSec / 1000.0f;
	Elapsed += dt;

	// A new game at the start and after every game over (the engine starts the first one by itself)
	static bool wasInGame = false;
	if (pb::game_mode == GameModes::InGame && !wasInGame)
		Games++;
	wasInGame = pb::game_mode == GameModes::InGame;
	if (pb::game_mode != GameModes::InGame)
	{
		GameOverWait += dt;
		if (GameOverWait > 2.0f)
		{
			GameOverWait = 0.0f;
			pb::replay_level(false);
		}
		if (Elapsed >= Seconds)
			finish("");
		return;
	}

	// FT2_SHOT="x y dirX dirY speed mask delay" (development): once, after delay seconds of play, fire the ball from
	// that spot, to test one shot (a ramp, an orbit) without waiting for the self-test player to make it
	static bool shotDone = false;
	if (!shotDone && getenv("FT2_SHOT"))
	{
		float x, y, dx, dy, speed, delay;
		int mask;
		if (sscanf(getenv("FT2_SHOT"), "%f %f %f %f %f %d %f", &x, &y, &dx, &dy, &speed, &mask, &delay) == 7 &&
			Elapsed >= delay)
			for (auto ball : table->BallList)
				if (ball->ActiveFlag && !ball->CollisionComp && !ball->HasGroupFlag)
				{
					shotDone = true;
					// FT1_BLOCKER_DOWN=name: lower that blocker for the shot
					if (auto down = getenv("FT1_BLOCKER_DOWN"))
						for (auto part : table->ComponentList)
							if (auto blocker = dynamic_cast<TBlocker*>(part))
								if (blocker->GroupName && !strcmp(blocker->GroupName, down))
									blocker->Ft1SetPosition(-1);
					auto len = std::sqrt(dx * dx + dy * dy);
					ball->Position = {x, y, ball->Radius};
					ball->Direction = {dx / len, dy / len, 0};
					ball->Speed = speed;
					ball->CollisionMask = mask;
					ball->CollisionFlag = 0;
					fprintf(stderr, "SHOT fired %.1f %.1f\n", x, y);
					break;
				}
	}
	if (getenv("FT2_SHOT") && shotDone)
	{
		static int traceFrame = 0;
		for (auto ball : table->BallList)
			if (ball->ActiveFlag && ++traceFrame % 6 == 0)
				fprintf(stderr, "SHOT ball %.1f %.1f z %.1f speed %.1f mask %d flag %d comp %s\n", ball->Position.X,
				        ball->Position.Y, ball->Position.Z, ball->Speed, ball->CollisionMask, ball->CollisionFlag,
				        ball->CollisionComp && ball->CollisionComp->GroupName ? ball->CollisionComp->GroupName : "-");
	}

	bool anyActive = false;
	TBall* moving = nullptr;
	for (auto ball : table->BallList)
		if (ball->ActiveFlag && !ball->HasGroupFlag)
		{
			anyActive = true;
			moving = ball;
		}
	// At the plunger: near its spot, or anywhere in the lane straight below/above it (Skulduggery's cannon ball rests
	// a few ball widths down the lane from the plunger's own position)
	bool atPlunger = moving && moving->Speed < moving->Radius &&
		(distance(moving->Position, table->PlungerPosition) < moving->Radius * 4.0f ||
		 (std::fabs(moving->Position.X - table->PlungerPosition.X) < moving->Radius * 2.0f &&
		  std::fabs(moving->Position.Y - table->PlungerPosition.Y) < moving->Radius * 15.0f));

	// Ball accounting: a ball is "in play" from its launch until no ball is left on the table
	if (anyActive && !atPlunger && !BallInPlay)
	{
		BallInPlay = true;
		BallTime = 0.0f;
	}
	if (BallInPlay)
	{
		BallTime += dt;
		LongestBall = std::max(LongestBall, BallTime);
		if (!anyActive)
		{
			BallInPlay = false;
			Balls++;
		}
		else if (BallTime > BallLimit)
		{
			finish("ball in play over " + std::to_string(static_cast<int>(BallLimit)) + " s (never drains?)");
			return;
		}
	}

	// No ball on the table for a long time during a game (a ball kept in a sink or kickout that nothing lets go)
	static float noBallTime = 0.0f;
	if (!anyActive && pb::game_mode == GameModes::InGame)
	{
		noBallTime += dt;
		if (noBallTime > 90.0f)
		{
			finish("no ball on the table for 90 s (held somewhere?)");
			return;
		}
	}
	else
		noBallTime = 0.0f;

	// A ball sitting still away from the plunger (stuck on something)
	if (moving && !atPlunger && moving->Speed < 0.05f * moving->Radius && distance(moving->Position, StillPos) < moving->Radius)
	{
		StillTime += dt;
		if (StillTime > 25.0f)
		{
			char where[96];
			snprintf(where, sizeof where, "ball still for 25 s at %.1f,%.1f", moving->Position.X, moving->Position.Y);
			finish(where);
			return;
		}
	}
	else
	{
		StillTime = 0.0f;
		if (moving)
			StillPos = moving->Position;
	}

	// Plunger: pull for a random 0.1-1.6 s once the ball rests on it
	if (PlungerHold >= 0.0f)
	{
		PlungerHold -= dt;
		if (PlungerHold < 0.0f)
		{
			table->Message(MessageCode::PlungerInputReleased, pb::time_now);
			Launches++;
			PlungerWait = 0.0f;
		}
	}
	else if (atPlunger || !anyActive)
	{
		PlungerWait += dt;
		if (PlungerWait > 1.0f)
		{
			table->Message(MessageCode::PlungerInputPressed, pb::time_now);
			PlungerHold = 0.1f + RandFloat() * 1.5f;
		}
	}

	sweep::frame(table, dt);

	// Flippers: flip a side when a ball comes near one of its flippers; after 6 s without a flip, a random side
	// (as a player answers a rule's question, e.g. Mad Scientist's flask: left mixes, right empties)
	if (getenv("FT2_HANDS_OFF")) // development: ROM_SHOTS works the flippers
		return;
	const std::vector<TFlipper*>* sides[2] = {&table->FlippersL, &table->FlippersR};
	static float idleFlip = 0.0f;
	idleFlip += dt;
	for (int side = 0; side < 2; side++)
	{
		if (idleFlip > 6.0f && FlipHold[side] <= 0.0f && side == std::rand() % 2 && !sweep::On())
		{
			table->Message(side ? MessageCode::RightFlipperInputPressed : MessageCode::LeftFlipperInputPressed,
			               pb::time_now);
			FlipHold[side] = 0.18f;
			idleFlip = 0.0f;
			continue;
		}
		if (FlipHold[side] > 0.0f)
		{
			FlipHold[side] -= dt;
			if (FlipHold[side] <= 0.0f)
			{
				table->Message(side ? MessageCode::RightFlipperInputReleased : MessageCode::LeftFlipperInputReleased,
				               pb::time_now);
				FlipCool[side] = 0.25f;
			}
			continue;
		}
		if (sweep::On())
			continue;
		if (FlipCool[side] > 0.0f)
		{
			FlipCool[side] -= dt;
			continue;
		}
		if (ball_near(*sides[side], table))
		{
			table->Message(side ? MessageCode::RightFlipperInputPressed : MessageCode::LeftFlipperInputPressed,
			               pb::time_now);
			FlipHold[side] = 0.18f;
			idleFlip = 0.0f;
		}
	}

	if (Elapsed >= Seconds)
	{
		if (Launches == 0)
			finish("no ball was ever launched");
		else
			finish("");
	}
}
