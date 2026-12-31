// The Addams Family's playfield (see addams.h). Coordinates are the Visual Pinball table's; the routines named in the
// comments are its script's.

#include "pch.h"
#include "addams.h"

#include "control.h"
#include "ft_log.h"
#include "gdrv.h"
#include "loader.h"
#include "options.h"
#include "pb.h"
#include "render.h"
#include "score.h"
#include "Sound.h"
#include "TBall.h"
#include "TDrain.h"
#include "TFlipper.h"
#include "TLight.h"
#include "TPinballTable.h"
#include "TPlunger.h"
#include "TTextBox.h"
#include "vpx_rules.h"
#include "wpc.h"
#include "wpc_sound.h"

#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
	constexpr float Scale = 0.012f, Wide = 952.965f, High = 2164.76f;
	constexpr float Gravity = 18175.0f; // the table's 1.8175 per 10 ms squared, in units a second squared
	constexpr float Slope = 0.1132f;    // sin 6.5 degrees
	constexpr int BallsInMachine = 3;

	// where the program keeps what the engine wants to know (L-7), found by comparing its memory during a game
	constexpr uint16_t RamInGame = 0x0086, RamPlayer = 0x040F, RamBall = 0x0410, RamScore = 0x172F;

	struct Spot
	{
		float X, Y, Z;
	};

	vector2 World(float x, float y)
	{
		return {(Wide / 2 - x) * Scale, (y - High / 2) * Scale};
	}

	Spot OnTable(const TBall* ball)
	{
		return {Wide / 2 - ball->Position.X / Scale, ball->Position.Y / Scale + High / 2, 0};
	}

	// ---- the boards ----

	struct Machine : WpcBoard
	{
		WpcSoundBoard Speaker;
		bool Quiet = false; // while time is made up for: no sound

		void SoundWrite(int port, uint8_t value) override
		{
			if (Quiet)
				return;
			if (port)
				Speaker.PowerOn();
			else
				Speaker.Command(value);
		}
		uint8_t SoundRead(int port) override { return Quiet ? 0 : Speaker.Reply(port == 1); }
		void SoundRun(int cycles) override
		{
			if (!Quiet)
				Speaker.Run(cycles);
		}
	};

	struct Motor // cvpmMyMech, one coil, there and back
	{
		int Coil, Out, In; // the coil, the switches at either end
		float Way;         // seconds
		float Steps;
		float At = 0;
		int Direction = 1;
		bool Turning = false;

		Motor(int coil, int out, int in, float way, float steps) : Coil(coil), Out(out), In(in), Way(way), Steps(steps) {}

		void Run(WpcBoard& board, float seconds)
		{
			Turning = board.CoilNow(Coil);
			if (Turning)
			{
				At += Direction * Steps * seconds / Way;
				if (At >= Steps)
				{
					At = 2 * Steps - At;
					Direction = -1;
				}
				else if (At < 0)
				{
					At = -At;
					Direction = 1;
				}
			}
			board.Switch(Out, At >= Steps - 1);
			board.Switch(In, At <= 1);
		}
	};

	// ---- ways off the playfield ----

	// A ball on one of these is moved along its middle line, with the table's gravity (APPROXIMATION: it does not touch
	// the sides). Heights are the table's ramps'.
	enum class End { Upper, Split, Release, Swamp, Lockup, Chair, HandHole, Eject };
	struct Rail
	{
		const char* Name;
		std::vector<Spot> Points;
		std::vector<std::pair<int, Spot>> Switches;
		End Then;
		float Least;          // the speed it keeps at least (the subway's slope is not in the table), 0: free
		float OutX, OutY, OutSpeed; // Release: where to, and at most how fast. Eject: how fast
		const char* Sound;    // on entering
		const char* EndSound;
		std::vector<float> At;
		std::vector<float> SwitchAt;
	};

	Rail LeftRamp{"left ramp", {{308, 665, 0}, {294, 654, 5}, {250, 605, 25}, {234, 585, 32}, {194, 521, 62}, {180, 490, 70}, {170, 449, 78},
		{166, 412, 86}, {165, 336, 100}, {166, 291, 104}, {151, 251, 107}, {116, 240, 108}, {84, 250, 108}, {66, 281, 108}},
		{{61, {268, 638, 0}}}, End::Upper, 0, 0, 0, 0, "snd_ramp", nullptr};
	Rail RightRamp{"right ramp", {{548, 540, 0}, {548, 505, 8}, {541, 343, 45}, {513, 247, 70}, {455, 158, 95}, {378, 121, 110}, {313, 110, 120},
		{251, 109, 125}, {213, 110, 124}, {151, 121, 122}, {109, 146, 121}, {83, 175, 120}, {68, 230, 112}, {65, 285, 108}},
		{{64, {541, 485, 0}}, {65, {122, 138, 0}}}, End::Upper, 0, 0, 0, 0, "snd_ramp", nullptr};
	Rail UpperRamp{"upper left ramp", {{65, 287, 108}, {65, 292, 108}, {61, 635, 107}, {61, 650, 107}}, {{66, {64, 374, 0}}}, End::Split, 250, 0, 0, 0,
		nullptr, nullptr};
	Rail WireRamp{"wire ramp", {{61, 650, 107}, {66, 688, 106}, {83, 731, 105}, {114, 760, 104}, {174, 799, 100}, {176, 801, 98}, {667, 1108, 95},
		{703, 1133, 94}, {756, 1211, 92}, {764, 1366, 88}, {763, 1503, 85}, {763, 1530, 0}}, {{58, {777, 1414, 0}}}, End::Release, 250, 0, 1, 700,
		"snd_wireramp", "snd_drop_wire"};
	Rail BumperRamp{"ramp to the jets", {{61, 650, 107}, {61, 775, 106}, {64, 962, 90}, {65, 1091, 78}, {64, 1121, 0}}, {}, End::Release, 250, 0, 1, 700,
		nullptr, "snd_drop_ramp"};
	Rail LaunchRamp{"launch ramp", {{899, 1015, 0}, {903, 702, 43}, {903, 578, 55}, {896, 528, 60}, {885, 496, 60}, {862, 450, 60}, {824, 407, 60},
		{769, 354, 58}, {755, 340, 0}}, {}, End::Release, 0, -0.70f, -0.71f, 2500, "snd_launch", "snd_drop_launch"};
	Rail ThingRamp{"Thing's ramp", {{390, 405, 0}, {383, 308, 24}, {379, 238, 43}, {395, 200, 45}, {420, 200, 44}, {450, 222, 30}, {500, 262, 10}, {560, 282, 0},
		{592, 310, 0}}, {{63, {450, 222, 0}}}, End::Release, 0, 0.777f, 0.629f, 900, "snd_thing_ramp", nullptr};
	Rail Vault{"vault", {{700, 440, 0}, {733, 457, -55}, {774, 480, -62}, {821, 516, -75}, {853, 549, -75}, {906, 824, -75}, {907, 898, -75}, {904, 1009, -75},
		{890, 1053, -75}, {850, 1150, -75}, {814, 1234, -75}}, {{68, {770, 477, 0}}}, End::Swamp, 700, 0, 0, 0, "snd_vault", "snd_swamp_hit"};
	Rail Subway{"subway", {{910, 235, -75}, {881, 439, -75}, {867, 497, -75}, {853, 549, -75}, {906, 824, -75}, {907, 898, -75}, {904, 1009, -75}, {890, 1053, -75},
		{850, 1150, -75}, {814, 1234, -75}}, {}, End::Swamp, 700, 0, 0, 0, "snd_subway", "snd_swamp_hit"};
	Rail HandDrop{"Thing's hole", {{815, 186, -40}, {875, 165, -75}, {908, 171, -75}, {916, 190, -75}, {910, 234, -75}}, {}, End::HandHole, 500, 0, 0, 0,
		"snd_thing_drop", nullptr};
	Rail SwampScoop{"swamp scoop", {{772, 1150, 0}, {774, 1195, -60}, {746, 1259, -75}, {724, 1319, -75}}, {}, End::Lockup, 600, 0, 0, 0, "snd_swamp_in", nullptr};
	Rail SwampShift{"swamp release", {{774, 1340, -75}, {724, 1319, -75}}, {}, End::Lockup, 500, 0, 0, 0, "snd_swamp_release", nullptr};
	Rail SwampKick{"swamp kick", {{724, 1319, -75}, {760, 1227, -75}, {774, 1190, -40}, {768, 1140, 0}, {738, 1100, 0}}, {}, End::Eject, 2600, -0.70f, 0.71f, 1500,
		"snd_swamp_out", nullptr};
	Rail ChairIn{"chair", {{375, 1062, 0}, {375, 1090, -60}, {375, 1136, -75}}, {}, End::Chair, 500, 0, 0, 0, "snd_chair_in", nullptr};
	Rail ChairKick{"chair kick", {{375, 1136, -75}, {375, 1080, -70}, {375, 1048, -20}, {375, 1060, 0}, {375, 1108, 0}}, {}, End::Eject, 2200, 0, 1, 1200,
		"snd_chair_out", nullptr};
	Rail* const Rails[] = {&LeftRamp, &RightRamp, &UpperRamp, &WireRamp, &BumperRamp, &LaunchRamp, &ThingRamp, &Vault, &Subway, &HandDrop,
	                       &SwampScoop, &SwampShift, &SwampKick, &ChairIn, &ChairKick};

	struct Mouth // the line across a ramp's foot
	{
		Rail* Way;
		Spot A, B;     // the ball enters from the side A->B has on its right, seen from above
	};
	const Mouth Mouths[] = {
		{&LeftRamp, {262, 690, 0}, {356, 616, 0}}, {&RightRamp, {470, 540, 0}, {626, 540, 0}},
		{&ThingRamp, {326, 405, 0}, {456, 405, 0}}, {&LaunchRamp, {862, 1015, 0}, {940, 1015, 0}}};

	struct Rider
	{
		TBall* Ball;
		Rail* Way;
		float At, Speed;
	};
	std::vector<Rider> Riders;

	// places that hold a ball until a coil lets it go
	enum Place { Saucer, Hand, ThingHole, SwampLower, SwampMiddle, SwampUpper, Lockup, ChairSeat, PlaceCount };
	struct Held
	{
		int Switch;
		Spot At;
		TBall* Ball;
	} Holds[PlaceCount] = {{87, {646, 343, -20}, nullptr}, {0, {646, 343, 0}, nullptr}, {77, {910, 235, -75}, nullptr},
	                       {73, {774, 1340, -75}, nullptr}, {72, {792, 1295, -75}, nullptr}, {71, {814, 1234, -75}, nullptr},
	                       {74, {724, 1319, -75}, nullptr}, {43, {375, 1136, -75}, nullptr}};
	std::map<TBall*, float> NotBefore; // a ball just let go is not caught again at once
	std::map<TBall*, Spot> Before;     // where each ball was at the last update

	// rollovers and light beams: number, place, reach
	const struct
	{
		int Number;
		float X, Y, Reach;
	} Zones[] = {{25, 765, 1597, 24}, {26, 835, 1628, 24}, {38, 139, 135, 34}, {67, 524, 142, 34}, {75, 56, 1619, 24}, {76, 184, 1567, 24},
	             {78, 121, 1566, 24}, {57, 113, 1227, 26}, {51, 894, 1176, 30}, {53, 640, 686, 17}, {54, 667, 694, 17}, {55, 696, 701, 17},
	             {56, 724, 709, 17}};

	const std::map<std::string, int> Touches = {
		{"Bumper1", 31}, {"Bumper2", 32}, {"Bumper3", 33}, {"Bumper4", 34}, {"Bumper5", 35}, {"LeftSlingShot", 36},
		{"RightSlingShot", 37}, {"SW41", 41}, {"SW42", 42}, {"SW44a1", 44}, {"SW44a2", 44}, {"sw44b1", 44}, {"sw44b2", 44},
		{"SW45", 45}, {"SW47", 47}, {"SW48", 48}, {"SW62", 62}, {"sw86", 86}};

	// ---- state ----

	TPinballTable* Table = nullptr;
	std::unique_ptr<Machine> Board;
	Motor Bookcase(27, 81, 82, 100 / 60.0f, 90), HandMotor(25, 85, 84, 175 / 60.0f, 60);
	std::map<std::string, TPinballComponent*> Parts;
	std::map<std::string, int> Sounds;
	TLight* Lamps[89] = {};
	int LampShown[89];
	int BookcaseShown, HandShown, DiverterShown;
	std::vector<TPinballComponent*> OpenParts, ShutParts;

	int Trough;            // balls lying in it
	float TroughMoves;     // they are rolling down
	int Outhole;           // balls waiting there
	float OutholeKick, ServeIn;
	int StartsLeft;        // presses of the start button still to come (one a player)
	float StartIn;
	bool Playing, WasPlaying;
	float LampIn, DisplayIn, MissingFor, NudgeAge;
	uint8_t FlippersUp;
	bool Buttons[2];
	int ShownBall, ShownPlayer;

	float Random() { return RandFloat() * 2 - 1; }

	void Note(const std::string& what)
	{
		if (pb::DevDebug)
			ftlog::Line("Addams: " + what);
	}

	void Play(const char* name, TPinballComponent* source = nullptr)
	{
		auto it = name ? Sounds.find(name) : Sounds.end();
		if (it != Sounds.end())
			loader::play_sound(it->second, source, "addams");
	}

	// ---- sound: the sound board's output, mixed into the engine's ----

	constexpr size_t RingSize = 1 << 15;
	float Ring[RingSize];
	std::atomic<size_t> RingIn{0}, RingOut{0};
	std::atomic<int> RingVolume{0};
	int MixRate, MixChannels;
	float LastSample;

	void MixIn(void*, Uint8* stream, int bytes)
	{
		auto out = reinterpret_cast<Sint16*>(stream);
		int frames = bytes / 2 / MixChannels;
		auto from = RingOut.load(), to = RingIn.load();
		float volume = RingVolume.load() / static_cast<float>(MIX_MAX_VOLUME);
		for (int k = 0; k < frames; k++)
		{
			if (from != to)
				LastSample = Ring[from++ % RingSize];
			else
				LastSample *= 0.995f; // nothing there yet: fade, no click
			int value = static_cast<int>(LastSample * volume * 26000);
			for (int c = 0; c < MixChannels; c++, out++)
				*out = static_cast<Sint16>(Clamp(*out + value, -32768, 32767));
		}
		RingOut.store(from);
	}

	void StartMixing()
	{
		Uint16 format = 0;
		MixRate = MixChannels = 0;
		RingIn = RingOut = 0;
		LastSample = 0;
		if (!Mix_QuerySpec(&MixRate, &format, &MixChannels) || format != AUDIO_S16SYS || MixChannels < 1)
		{
			MixRate = 0;
			ftlog::Line("Addams: no sound from the machine's sound board (the audio device's format)");
			return;
		}
		Board->Speaker.SetRate(MixRate);
		Mix_SetPostMix(MixIn, nullptr);
	}

	void SendSound()
	{
		auto& made = Board->Speaker.Out;
		if (MixRate)
		{
			RingVolume = options::Options.Sounds ? static_cast<int>(options::Options.SoundVolume) : 0;
			auto in = RingIn.load();
			auto waiting = in - RingOut.load();
			// never more than 0.12 s behind
			size_t room = static_cast<size_t>(MixRate * 0.12f);
			size_t skip = waiting + made.size() > room ? std::min(made.size(), waiting + made.size() - room) : 0;
			for (size_t k = skip; k < made.size(); k++)
				Ring[in++ % RingSize] = made[k];
			RingIn = in;
		}
		made.clear();
	}

	// ---- balls ----

	float Length(const Spot& a, const Spot& b)
	{
		return std::sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y) + (a.Z - b.Z) * (a.Z - b.Z));
	}

	void Measure(Rail& rail)
	{
		rail.At.assign(1, 0.0f);
		for (size_t k = 1; k < rail.Points.size(); k++)
			rail.At.push_back(rail.At.back() + Length(rail.Points[k - 1], rail.Points[k]));
		rail.SwitchAt.clear();
		for (auto& sw : rail.Switches) // the nearest place on the way
		{
			float best = 1e9f, at = 0;
			for (size_t k = 1; k < rail.Points.size(); k++)
			{
				auto &a = rail.Points[k - 1], &b = rail.Points[k];
				float dx = b.X - a.X, dy = b.Y - a.Y, len = dx * dx + dy * dy;
				float t = len > 0 ? Clamp(((sw.second.X - a.X) * dx + (sw.second.Y - a.Y) * dy) / len, 0.0f, 1.0f) : 0;
				float d = std::hypot(a.X + t * dx - sw.second.X, a.Y + t * dy - sw.second.Y);
				if (d < best)
				{
					best = d;
					at = rail.At[k - 1] + t * (rail.At[k] - rail.At[k - 1]);
				}
			}
			rail.SwitchAt.push_back(at);
		}
	}

	void PutAt(TBall* ball, const Spot& spot)
	{
		auto at = World(spot.X, spot.Y);
		ball->Position.X = at.X;
		ball->Position.Y = at.Y;
		ball->Position.Z = spot.Z * Scale + ball->Radius;
	}

	void Take(TBall* ball) // off the playfield: the engine leaves it alone
	{
		ball->CollisionComp = Table->Drain;
		ball->CollisionMask = 0;
		ball->CollisionFlag = 0;
		ball->Speed = 0;
		ball->Direction = {};
	}

	void Release(TBall* ball, const Spot& spot, float dx, float dy, float speed) // back onto it
	{
		PutAt(ball, {spot.X, spot.Y, 0});
		ball->CollisionComp = nullptr;
		ball->CollisionMask = 1;
		ball->CollisionFlag = 0;
		ball->EdgeCollisionCount = 0;
		ball->Direction = {-dx, dy, 0};
		maths::normalize_2d(ball->Direction);
		ball->Speed = speed * Scale;
		ball->StuckCounter = 0;
		ball->LastActiveTime = pb::time_ticks;
		NotBefore[ball] = pb::time_now + 0.4f;
		Before[ball] = {spot.X, spot.Y, 0};
	}

	void Ride(TBall* ball, Rail* rail, float speed)
	{
		Take(ball);
		Riders.push_back({ball, rail, 0, speed});
		PutAt(ball, rail->Points[0]);
		Play(rail->Sound, ball);
		Note(std::string("ball on the ") + rail->Name + " at " + std::to_string(static_cast<int>(speed)));
	}

	bool Hold(Place place, TBall* ball)
	{
		auto& hold = Holds[place];
		if (hold.Ball)
			return false;
		Take(ball);
		hold.Ball = ball;
		PutAt(ball, hold.At);
		if (hold.Switch)
			Board->Switch(hold.Switch, true);
		Note("ball held, switch " + std::to_string(hold.Switch));
		return true;
	}

	TBall* LetGo(Place place)
	{
		auto& hold = Holds[place];
		auto ball = hold.Ball;
		hold.Ball = nullptr;
		if (hold.Switch)
			Board->Switch(hold.Switch, false);
		return ball;
	}

	bool Arrive(Rider& rider) // at the end of its way; false: it waits there
	{
		auto ball = rider.Ball;
		auto& rail = *rider.Way;
		auto last = rail.Points.back();
		auto next = [&](Rail& way)
		{
			rider.Way = &way;
			rider.At = 0;
			Play(way.Sound, ball);
			return false; // it goes on
		};
		switch (rail.Then)
		{
		case End::Upper: return next(UpperRamp);
		case End::Split: return next(DiverterShown == 1 ? BumperRamp : WireRamp); // DivertRamp
		case End::Release:
		{
			Play(rail.EndSound, ball);
			Release(ball, last, rail.OutX, rail.OutY, std::min(std::max(rider.Speed, 150.0f), rail.OutSpeed));
			NotBefore[ball] = 0; // a hole may take it at once: Thing's lies right behind his ramp
			return true;
		}
		case End::Eject:
		{
			// the strength and spread of these kicks are by feel (APPROXIMATION): the table's scoops turn them by collisions
			float turn = Random() * 0.10f;
			Release(ball, last, rail.OutX * std::cos(turn) - rail.OutY * std::sin(turn), rail.OutX * std::sin(turn) + rail.OutY * std::cos(turn),
			        rail.OutSpeed * (1 + 0.1f * Random()));
			return true;
		}
		case End::Swamp:
			for (auto place : {SwampLower, SwampMiddle, SwampUpper})
				if (!Holds[place].Ball)
				{
					Play(rail.EndSound, ball);
					return Hold(place, ball);
				}
			return false;
		case End::Lockup: return Hold(Lockup, ball);
		case End::Chair: return Hold(ChairSeat, ball);
		case End::HandHole: return Hold(ThingHole, ball);
		}
		return false;
	}

	void MoveRiders(float seconds)
	{
		for (size_t k = 0; k < Riders.size();)
		{
			auto& rider = Riders[k];
			auto& rail = *rider.Way;
			size_t part = 1;
			while (part + 1 < rail.At.size() && rail.At[part] <= rider.At)
				part++;
			auto a = rail.Points[part - 1], b = rail.Points[part];
			float size = std::max(rail.At[part] - rail.At[part - 1], 0.01f);
			// downhill along the way: the table's slope and the ramp's own
			float pull = Gravity * (Slope * (b.Y - a.Y) - (b.Z - a.Z)) / size;
			rider.Speed += pull * seconds - rider.Speed * 0.12f * seconds;
			rider.Speed = std::min(rider.Speed, 6000.0f);
			if (rail.Least > 0)
				rider.Speed = std::max(rider.Speed, rail.Least);
			float from = rider.At;
			rider.At += rider.Speed * seconds;
			for (size_t s = 0; s < rail.Switches.size(); s++)
				if ((from < rail.SwitchAt[s]) != (rider.At < rail.SwitchAt[s]))
					Board->Pulse(rail.Switches[s].first);
			bool gone = false;
			if (rider.At < 0) // it did not make it: back down
			{
				auto n = rail.Points[1], m = rail.Points[0];
				float len = std::max(std::hypot(m.X - n.X, m.Y - n.Y), 0.01f);
				Note(std::string("rolls back from the ") + rail.Name);
				Release(rider.Ball, m, (m.X - n.X) / len, (m.Y - n.Y) / len, std::min(-rider.Speed, 2500.0f));
				gone = true;
			}
			else if (rider.At >= rail.At.back())
			{
				rider.At = rail.At.back();
				gone = Arrive(rider);
			}
			if (gone)
			{
				Riders.erase(Riders.begin() + k);
				continue;
			}
			auto& way = *rider.Way;
			part = 1;
			while (part + 1 < way.At.size() && way.At[part] <= rider.At)
				part++;
			float t = (rider.At - way.At[part - 1]) / std::max(way.At[part] - way.At[part - 1], 0.01f);
			auto &p = way.Points[part - 1], &q = way.Points[part];
			PutAt(rider.Ball, {p.X + (q.X - p.X) * t, p.Y + (q.Y - p.Y) * t, p.Z + (q.Z - p.Z) * t});
			k++;
		}
	}

	float Nearest(const Spot& a, const Spot& b, float x, float y) // from the way a ball went to a point
	{
		float dx = b.X - a.X, dy = b.Y - a.Y, len = dx * dx + dy * dy;
		float t = len > 0 ? Clamp(((x - a.X) * dx + (y - a.Y) * dy) / len, 0.0f, 1.0f) : 0;
		return std::hypot(a.X + t * dx - x, a.Y + t * dy - y);
	}

	bool Within(const Spot& p, float x0, float y0, float x1, float y1)
	{
		return p.X >= x0 && p.X <= x1 && p.Y >= y0 && p.Y <= y1;
	}

	void WatchPlayfield()
	{
		std::map<int, bool> closed;
		for (auto& zone : Zones)
			closed[zone.Number] = false;
		bool inLane = false;
		for (auto ball : Table->BallList)
		{
			if (!ball->ActiveFlag || ball->CollisionComp || ball->CollisionMask != 1)
				continue;
			auto now = OnTable(ball);
			auto found = Before.find(ball);
			auto was = found == Before.end() || Length(found->second, now) > 200 ? now : found->second;
			Before[ball] = now;
			float speed = ball->Speed / Scale;
			if (now.Y > 1975 && now.X < 864) // past the drain's line at its very end
			{
				ball->Disable();
				Outhole++;
				Play("snd_drain");
				continue;
			}
			for (auto& zone : Zones)
				if (Nearest(was, now, zone.X, zone.Y) < zone.Reach)
					closed[zone.Number] = true;
			inLane |= now.X > 866 && now.Y > 1770;
			if (NotBefore[ball] > pb::time_now)
				continue;
			bool taken = false;
			for (auto& mouth : Mouths)
			{
				auto side = [&](const Spot& p)
				{
					return (mouth.B.X - mouth.A.X) * (p.Y - mouth.A.Y) - (mouth.B.Y - mouth.A.Y) * (p.X - mouth.A.X);
				};
				float s0 = side(was), s1 = side(now);
				if (s0 <= 0 || s1 > 0)
					continue;
				float t = s0 / (s0 - s1), x = was.X + t * (now.X - was.X);
				if (x < mouth.A.X || x > mouth.B.X)
					continue;
				auto &a = mouth.Way->Points[0], &b = mouth.Way->Points[1];
				float len = std::hypot(b.X - a.X, b.Y - a.Y);
				// only the speed up the ramp counts; the rest is lost on its sides (APPROXIMATION)
				float along = (-ball->Direction.X * (b.X - a.X) + ball->Direction.Y * (b.Y - a.Y)) / len;
				Ride(ball, mouth.Way, speed * (0.35f + 0.65f * std::max(along, 0.0f)));
				taken = true;
				break;
			}
			if (taken)
				continue;
			if (Within(now, 345, 1036, 406, 1088)) // ChairKickerS
				Ride(ball, &ChairIn, 500);
			else if (Within(now, 768, 1062, 858, 1282) || Within(now, 742, 1150, 768, 1240)) // SwampScoopS, the hole behind it
				Ride(ball, &SwampScoop, 500);
			else if (Within(now, 660, 408, 742, 482)) // VaultTrigger, behind the bookcase
				Ride(ball, &Vault, 500);
			else if (Nearest(was, now, 646, 343) < 22 && speed < 1700 && !Holds[Saucer].Ball) // ThingSaucer
			{
				Hold(Saucer, ball);
				Play("snd_thing_in", ball);
			}
		}
		for (auto& zone : closed)
		{
			if (zone.second)
				Board->Pulse(zone.first, 0.03); // stays closed while the ball is there
		}
		Board->Switch(27, inLane);
	}

	void Magnets(float seconds) // cvpmMagnet of Visual Pinball's core.vbs, strength 8, size 100
	{
		static const struct
		{
			int Coil;
			float X, Y;
		} magnets[] = {{16, 377, 1403}, {23, 480, 1228}, {24, 579, 1404}};
		for (auto& magnet : magnets)
		{
			if (!Board->Coil(magnet.Coil))
				continue;
			for (auto ball : Table->BallList)
			{
				if (!ball->ActiveFlag || ball->CollisionComp)
					continue;
				auto at = OnTable(ball);
				float dx = at.X - magnet.X, dy = at.Y - magnet.Y, away = std::max(std::hypot(dx, dy), 1.0f);
				if (away > 100)
					continue;
				float ratio = away / 150;
				float force = 8 * std::exp(-0.2f / ratio) / (ratio * ratio * 56) * 1.5f; // per 10 ms
				float steps = seconds * 100;
				float vx = -ball->Direction.X * ball->Speed / Scale / 100, vy = ball->Direction.Y * ball->Speed / Scale / 100;
				float keep = std::pow(0.985f, steps);
				vx = (vx - dx * force / away * steps) * keep;
				vy = (vy - dy * force / away * steps) * keep;
				ball->Direction = {-vx, vy, 0};
				ball->Speed = maths::normalize_2d(ball->Direction) * Scale * 100;
			}
		}
	}

	int Accounted() // every ball that is somewhere
	{
		int count = Trough + Outhole + (ServeIn > 0 ? 1 : 0) + (OutholeKick > 0 ? 1 : 0);
		for (auto ball : Table->BallList)
			count += ball->ActiveFlag ? 1 : 0;
		return count;
	}

	void Balls(float seconds)
	{
		if (Board->TakeCoil(5) && Outhole > 0 && OutholeKick <= 0) // BallDrain
		{
			Outhole--;
			OutholeKick = 0.5f;
			Play("snd_outhole");
		}
		if (OutholeKick > 0 && (OutholeKick -= seconds) <= 0)
			Trough++;
		if (Board->TakeCoil(4) && Trough > 0 && ServeIn <= 0 && !Board->SwitchState(27)) // BallKick
		{
			Trough--;
			TroughMoves = 0.35f;
			ServeIn = 0.45f;
			Play("snd_feed");
		}
		TroughMoves = std::max(0.0f, TroughMoves - seconds);
		if (ServeIn > 0 && (ServeIn -= seconds) <= 0)
		{
			if (auto ball = Table->AddBall(Table->PlungerPosition))
			{
				Before[ball] = OnTable(ball);
				NotBefore[ball] = 0;
				Note("ball served");
			}
		}
		Board->Switch(18, Outhole > 0);
		Board->Switch(17, Trough >= 1 && TroughMoves <= 0);
		Board->Switch(16, Trough >= 2);
		Board->Switch(15, Trough >= 3);
		// a ball the engine has taken off the table (a stuck one) comes back through the drain
		MissingFor = Accounted() < BallsInMachine ? MissingFor + seconds : 0;
		if (MissingFor > 1.0f)
		{
			std::string where;
		for (auto& last : Before)
			if (!last.first->ActiveFlag)
				where += " " + std::to_string(static_cast<int>(last.second.X)) + "," + std::to_string(static_cast<int>(last.second.Y));
		ftlog::Line("Addams: a ball was lost; put into the outhole. Last seen at" + where);
			Outhole++;
			MissingFor = 0;
		}
		int active = 0;
		for (auto ball : Table->BallList)
			active += ball->ActiveFlag ? 1 : 0;
		Table->MultiballCount = active;
		if (active)
			Table->BallInDrainFlag = 0;
	}

	void CoilsToParts()
	{
		if (pb::DevDebug)
		{
			static bool was[29];
			std::string on;
			for (int k : {1, 2, 3, 4, 5, 6, 7, 8, 16, 23, 24, 25, 26, 27, 28})
			{
				if (Board->Coil(k) && !was[k])
					on += " " + std::to_string(k);
				was[k] = Board->Coil(k);
			}
			if (!on.empty())
				Note("coils" + on);
		}
		if (Board->TakeCoil(1) && Holds[ChairSeat].Ball) // Chair
			Ride(LetGo(ChairSeat), &ChairKick, 2200);
		if (Board->TakeCoil(2))
			Play("snd_knocker");
		if (Board->TakeCoil(7) && Holds[ThingHole].Ball) // ThingKickout
			Ride(LetGo(ThingHole), &Subway, 700);
		if (Board->TakeCoil(8) && Holds[Lockup].Ball) // LockupKickout
			Ride(LetGo(Lockup), &SwampKick, 2600);
		if (Board->TakeCoil(26) && Holds[Saucer].Ball) // ThingEjectHole: 105 degrees
		{
			auto ball = LetGo(Saucer);
			float angle = (105 + 3 * Random()) * 0.0174533f;
			Release(ball, {668, 349, 0}, std::sin(angle), -std::cos(angle), 900);
			Play("snd_thing_out", ball);
		}
		if (Board->TakeCoil(28) && Holds[SwampLower].Ball) // SwampRelease
			Ride(LetGo(SwampLower), &SwampShift, 500);
		// the balls behind it roll on
		if (!Holds[SwampLower].Ball && Holds[SwampMiddle].Ball)
			Hold(SwampLower, LetGo(SwampMiddle));
		if (!Holds[SwampMiddle].Ball && Holds[SwampUpper].Ball)
			Hold(SwampMiddle, LetGo(SwampUpper));

		int diverter = Board->Coil(3) ? 1 : 0;
		if (diverter != DiverterShown)
		{
			DiverterShown = diverter;
			if (Parts["Diverter"])
				Parts["Diverter"]->SpriteSet(diverter);
			Play("snd_diverter");
		}
	}

	void ThingsHand()
	{
		int shown = Clamp(static_cast<int>(HandMotor.At / 5 + 0.5f), 0, 12);
		if (shown != HandShown && Parts["Hand"])
		{
			if (HandShown == 0)
				Play("snd_thing_motor");
			HandShown = shown;
			Parts["Hand"]->SpriteSet(shown);
		}
		bool magnet = Board->Coil(6);
		if (magnet && Holds[Saucer].Ball && HandMotor.At > 45) // ThingMagnet
		{
			auto ball = LetGo(Saucer);
			Hold(Hand, ball);
			Play("snd_thing_grab", ball);
		}
		if (!Holds[Hand].Ball)
			return;
		if (!magnet)
		{
			auto ball = LetGo(Hand);
			if (HandMotor.At < 30)
				Ride(ball, &HandDrop, 500);
			else
				Hold(Saucer, ball);
			return;
		}
		// TballTimer2: the ball hangs on the hand
		float turn = (72 - HandMotor.At * 2) * 0.0174533f;
		PutAt(Holds[Hand].Ball, {711.19f + 125.88f * 0.70711f * std::sin(turn), 241.01f - 125.88f * 0.70711f * std::sin(turn), -68 + 125.88f * std::cos(turn)});
	}

	void ShowBookcase() // BookCaseMotor
	{
		int shown = Clamp(static_cast<int>(Bookcase.At / 10 + 0.5f), 0, 9);
		if (shown == BookcaseShown)
			return;
		if (BookcaseShown == 0 || BookcaseShown == 9)
			Play("snd_bookcase");
		BookcaseShown = shown;
		if (Parts["Bookcase"])
			Parts["Bookcase"]->SpriteSet(shown);
		bool open = Bookcase.At > 60;
		for (auto part : OpenParts)
			part->ActiveFlag = open;
		for (auto part : ShutParts)
			part->ActiveFlag = !open;
	}

	void Flippers()
	{
		auto coils = Board->FlipperCoils();
		uint8_t up = 0;
		for (int k = 0; k < 4; k++) // lower right, lower left, upper right, upper left: power and hold coil each
			if (coils >> (k * 2) & 3)
				up |= 1 << k;
		static const char* const names[] = {"RightFlipper", "LeftFlipper", "Flipper1", "Flipper2"};
		for (int k = 0; k < 4; k++)
		{
			Board->FlipperButton(k * 2, up >> k & 1); // the end of stroke switch
			if ((up ^ FlippersUp) >> k & 1 && Parts[names[k]])
				Parts[names[k]]->Message(up >> k & 1 ? MessageCode::TFlipperExtend : MessageCode::TFlipperRetract, pb::time_now);
		}
		FlippersUp = up;
	}

	void ShowLamps(bool force)
	{
		for (int number = 11; number < 89; number++)
		{
			auto lamp = Lamps[number];
			if (!lamp)
				continue;
			int on = Board->Lamp(number) > 0.2f;
			if (on == LampShown[number] && !force)
				continue;
			LampShown[number] = on;
			lamp->Message(on ? MessageCode::TLightResetAndTurnOn : MessageCode::TLightResetAndTurnOff, 0.0f);
		}
	}

	std::map<int, TLight*> Flashers;
	std::map<int, int> FlasherShown;

	void ShowFlashers(bool force)
	{
		for (auto& flasher : Flashers)
		{
			int on = Board->Coil(flasher.first);
			auto& shown = FlasherShown[flasher.first];
			if (on == shown && !force)
				continue;
			shown = on;
			flasher.second->Message(on ? MessageCode::TLightResetAndTurnOn : MessageCode::TLightResetAndTurnOff, 0.0f);
		}
	}

	uint8_t DotsShown[128 * 32];

	void ShowDisplay(bool force)
	{
		auto part = Parts["Display"];
		if (!part || !part->ListBitmap || !part->RenderSprite)
			return;
		auto dots = Board->Dots();
		if (!force && std::equal(dots, dots + 128 * 32, DotsShown))
			return;
		std::copy(dots, dots + 128 * 32, DotsShown);
		auto& place = part->RenderSprite->BmpRect;
		render::DisplayPlace = SDL_Rect{place.XPosition, place.YPosition, place.Width, place.Height};
		auto bmp = part->ListBitmap->at(0).Bmp;
		// orange plasma, as on the machine
		static const ColorRgba tints[] = {ColorRgba(26, 10, 4, 255), ColorRgba(110, 44, 8, 255), ColorRgba(190, 82, 14, 255),
		                                  ColorRgba(255, 128, 28, 255)};
		static const ColorRgba gap{8, 3, 2, 255};
		float wide = bmp->Width / 128.0f, high = bmp->Height / 32.0f;
		bool round = wide >= 2.5f; // with dark lines between the dots, where there are pixels for them
		for (int y = 0; y < bmp->Height; y++)
		{
			int row = std::min(static_cast<int>(y / high), 31);
			bool edgeY = round && static_cast<int>((y + 1) / high) != row;
			for (int x = 0; x < bmp->Width; x++)
			{
				int column = std::min(static_cast<int>(x / wide), 127);
				bool edge = edgeY || (round && static_cast<int>((x + 1) / wide) != column);
				bmp->BmpBufPtr1[y * bmp->Stride + x] = edge ? gap : tints[dots[row * 128 + column]];
			}
		}
		part->RenderSprite->DirtyFlag = true;
	}

	// ---- the game ----

	long long PlayerScore(int player)
	{
		long long score = 0;
		for (int k = 0; k < 6; k++)
		{
			auto two = Board->Peek(static_cast<uint16_t>(RamScore + player * 6 + k));
			score = score * 100 + (two >> 4) * 10 + (two & 15);
		}
		return score;
	}

	void ReadGame()
	{
		Playing = Board->Peek(RamInGame) == 1;
		int player = Clamp(static_cast<int>(Board->Peek(RamPlayer)), 1, 4), ball = Board->Peek(RamBall);
		if (Playing)
		{
			for (int k = 0; k < Table->PlayerCount; k++)
			{
				int score = static_cast<int>(std::min(PlayerScore(k), 2000000000LL));
				if (Table->PlayerScores[k].ScoreStruct->Score != score)
					score::set(Table->PlayerScores[k].ScoreStruct, score);
				Table->PlayerScores[k].Score = score;
				if (k == player - 1)
					Table->CurScore = score;
			}
			if ((ball != ShownBall || player != ShownPlayer) && pb::InfoTextBox)
			{
				ShownBall = ball;
				ShownPlayer = player;
				char text[60];
				if (Table->PlayerCount > 1)
					snprintf(text, sizeof text, "Player %d - Ball %d", player, ball);
				else
					snprintf(text, sizeof text, "Ball %d", ball);
				pb::InfoTextBox->Clear();
				pb::InfoTextBox->Display(text, -1.0f);
				Note(text);
			}
		}
		else if (WasPlaying)
		{
			Note("game over, score " + std::to_string(Table->PlayerScores[0].Score));
			Table->Message(MessageCode::GameOver, 0.0f);
			pb::chk_highscore();
		}
		WasPlaying = Playing;
		score::show_board(player, Playing);
	}

	void RunBoard(float seconds)
	{
		while (seconds > 0.0001f)
		{
			float step = std::min(seconds, 0.004f);
			Board->Run(step);
			Bookcase.Run(*Board, step);
			HandMotor.Run(*Board, step);
			seconds -= step;
		}
	}

	void PassTime(float seconds) // makes up time at once, in silence
	{
		Board->Quiet = true;
		RunBoard(seconds);
		Board->Quiet = false;
	}

	// ADDAMS_SHOTS (development, with FT2_DEBUG=1): "seconds x y toX toY speed; seconds sN; seconds f1; ..." : waits, then fires a
	// ball from a place at another, closes switch N for a moment, or works the flippers (f1, f2, f0). Tries a shot or a feature on purpose
	std::vector<std::string> Shots;
	size_t ShotNext;
	float ShotIn;

	void FireShots(float seconds)
	{
		if (ShotNext >= Shots.size() || !Playing)
			return;
		float wait, x, y, toX, toY, speed;
		int number;
		auto text = Shots[ShotNext].c_str();
		if (sscanf(text, "%f", &wait) != 1 || (ShotIn += seconds) < wait)
			return;
		if (sscanf(text, "%f s%d", &wait, &number) == 2)
			Board->Pulse(number);
		else if (sscanf(text, "%f f%d", &wait, &number) == 2) // flipper buttons: 1 left, 2 right, 0 let go
		{
			addams::Input(number == 1 ? MessageCode::LeftFlipperInputPressed : MessageCode::LeftFlipperInputReleased);
			addams::Input(number == 2 ? MessageCode::RightFlipperInputPressed : MessageCode::RightFlipperInputReleased);
		}
		else if (sscanf(text, "%f %f %f %f %f %f", &wait, &x, &y, &toX, &toY, &speed) == 6)
		{
			TBall* free = nullptr;
			for (auto ball : Table->BallList)
				if (ball->ActiveFlag && !ball->CollisionComp)
					free = ball;
			if (!free)
				return;
			float len = std::hypot(toX - x, toY - y);
			Release(free, {x, y, 0}, (toX - x) / len, (toY - y) / len, speed);
			NotBefore[free] = 0;
		}
		Note(std::string("shot: ") + text);
		ShotNext++;
		ShotIn = 0;
	}

	std::string SaveName()
	{
		return pb::make_path_name("ADDAMS.NV");
	}

	void SwitchOn()
	{
		Trough = BallsInMachine;
		Outhole = 0;
		TroughMoves = OutholeKick = ServeIn = 0;
		Riders.clear();
		for (auto& hold : Holds)
			hold.Ball = nullptr;
		for (int number = 11; number < 89; number++)
			if (number % 10 >= 1 && number % 10 <= 8)
				Board->Switch(number, false);
		// the coin door is shut, one switch is always closed, three balls lie in the trough
		for (auto number : {22, 24, 15, 16, 17})
			Board->Switch(number, true);
		Board->PowerOn();
		PassTime(24); // its tests, up to the attract mode
		for (int k = 1; k <= 28; k++)
			Board->TakeCoil(k);
		Board->Speaker.PowerOn();
		Playing = WasPlaying = false;
	}

	void SaveSettings()
	{
		if (!Board)
			return;
		auto ram = Board->SaveRam();
		std::ofstream file(SaveName(), std::ios::binary);
		file.write(reinterpret_cast<const char*>(ram.data()), ram.size());
	}
}

bool addams::Link(TPinballTable* table)
{
	Clear();
	std::unique_ptr<Machine> board(new Machine());
	if (!board->Load(pb::make_path_name("addam_l7.rom")) || !board->Speaker.Load({pb::make_path_name("tafu18l1.rom")}))
	{
		ftlog::Line("Addams: addam_l7.rom or tafu18l1.rom is missing next to ADDAMS.DAT; the table runs without its rules");
		pb::ShowMessageBox(SDL_MESSAGEBOX_WARNING, "The Addams Family",
		                   "The machine's ROM files (addam_l7.rom, tafu18l1.rom) are not next to ADDAMS.DAT.\nThe table's rules are in them.");
		return false;
	}
	Board = std::move(board);
	Table = table;
	for (auto part : table->ComponentList)
	{
		if (!part->GroupName)
			continue;
		std::string name = part->GroupName;
		Parts[name] = part;
		auto light = dynamic_cast<TLight*>(part);
		if (!light)
			continue;
		auto number = std::atoi(name.c_str() + 1);
		if (name[0] == 'F')
			Flashers[number] = light;
		else if (name[0] == 'L' && number > 10 && number < 89)
			Lamps[number] = light;
	}
	for (auto name : {"Wall62", "Rubber12", "Rubber11", "Rubber13", "Rubber4"})
		if (Parts[name])
			OpenParts.push_back(Parts[name]);
	for (auto name : {"Wall58", "Rubber32", "Rubber31", "Rubber27", "Rubber28"})
		if (Parts[name])
			ShutParts.push_back(Parts[name]);
	for (auto group : loader::sound_groups())
		if (auto name = loader::query_name(group))
			Sounds[name] = loader::get_sound_id(group);
	for (auto rail : Rails)
		Measure(*rail);

	// Strengths set here, so that tables converted before get them too. The upper two flippers are weaker, as their
	// Strength in the table is (2800 to 3500)
	for (auto name : {"Flipper1", "Flipper2"})
		vpx_rules::SetFlipper(dynamic_cast<TFlipper*>(Parts[name]), 27, 1.05f);
	// Slingshot force 50: Visual Pinball gives half of it in the middle and less towards the ends; about 17 on average
	for (auto name : {"LeftSlingShot", "RightSlingShot"})
		if (auto part = dynamic_cast<TCollisionComponent*>(Parts[name]))
			part->Boost = 17 * vpx_rules::VpSpeed;

	// light beams, closed while nothing breaks them: in front of the bookcase and at both ends of the hand's way. Found by
	// trying: only so does the program answer to the bookcase's letters and send the hand out for a ball
	for (auto number : {53, 54, 55, 56, 84, 85})
		Board->SetOpto(number);
	std::ifstream file(SaveName(), std::ios::binary);
	std::vector<uint8_t> ram((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (ram.size() == 0x2000)
		Board->LoadRam(ram);
	else
		SwitchOn(); // the first time it restores its factory settings and wants to be switched on again
	SwitchOn();
	StartMixing();
	Shots.clear();
	ShotNext = 0;
	ShotIn = 0;
	if (pb::DevDebug && getenv("ADDAMS_SHOTS"))
	{
		std::string all = getenv("ADDAMS_SHOTS");
		for (size_t from = 0; from < all.size();)
		{
			auto to = std::min(all.find(';', from), all.size());
			Shots.push_back(all.substr(from, to - from));
			from = to + 1;
		}
	}
	return true;
}

void addams::Clear()
{
	if (Board)
	{
		Mix_SetPostMix(nullptr, nullptr);
		SaveSettings();
	}
	Board.reset();
	Table = nullptr;
	Parts.clear();
	Sounds.clear();
	Flashers.clear();
	FlasherShown.clear();
	OpenParts.clear();
	ShutParts.clear();
	Riders.clear();
	NotBefore.clear();
	Before.clear();
	for (auto& lamp : Lamps)
		lamp = nullptr;
	for (auto& shown : LampShown)
		shown = -1;
	BookcaseShown = HandShown = DiverterShown = -1;
	Bookcase.At = HandMotor.At = 0;
	Bookcase.Direction = HandMotor.Direction = 1;
	StartsLeft = 0;
	StartIn = LampIn = DisplayIn = MissingFor = 0;
	NudgeAge = 9;
	FlippersUp = 0;
	Buttons[0] = Buttons[1] = false;
	ShownBall = ShownPlayer = -1;
	Playing = WasPlaying = false;
}

void addams::Frame(float seconds)
{
	if (!Table || !Board)
		return;
	FireShots(seconds);
	WatchPlayfield();
	MoveRiders(seconds);
	Magnets(seconds);
	if (StartsLeft > 0 && (StartIn -= seconds) <= 0)
	{
		Board->Pulse(13, 0.1);
		StartsLeft--;
		StartIn = 1.0f;
	}
	RunBoard(seconds);
	NudgeAge += seconds;
	CoilsToParts();
	ThingsHand();
	ShowBookcase();
	Flippers();
	Balls(seconds);
	if ((LampIn -= seconds) <= 0)
	{
		LampIn = 0.03f;
		ShowLamps(false);
		ReadGame();
	}
	ShowFlashers(false);
	if ((DisplayIn -= seconds) <= 0)
	{
		DisplayIn = 0.02f;
		ShowDisplay(false);
	}
	SendSound();
}

bool addams::Input(MessageCode code)
{
	if (!Table || !Board)
		return false;
	int side;
	bool down;
	switch (code)
	{
	case MessageCode::LeftFlipperInputPressed: side = 1; down = true; break;
	case MessageCode::LeftFlipperInputReleased: side = 1; down = false; break;
	case MessageCode::RightFlipperInputPressed: side = 0; down = true; break;
	case MessageCode::RightFlipperInputReleased: side = 0; down = false; break;
	default: return false;
	}
	// each button closes the lower and the upper flipper's switch; the program works the coils
	Board->FlipperButton(side ? 3 : 1, down);
	Board->FlipperButton(side ? 7 : 5, down);
	return true;
}

void addams::Nudged()
{
	if (!Table || !Board)
		return;
	// the plumb bob: it touches when a push follows the last one closely (APPROXIMATION). The program counts the warnings
	if (NudgeAge < 0.6f)
	{
		Board->Pulse(14, 0.05);
		Note("tilt bob");
	}
	NudgeAge = 0;
}

float addams::Loudness(int soundIndex, TPinballComponent* source) // Vol
{
	auto ball = dynamic_cast<TBall*>(source);
	if (!ball || ball->CollisionComp)
		return 1.0f;
	static const char* const bySpeed[] = {"snd_rubber", "snd_metal", "snd_gate"};
	for (auto name : bySpeed)
	{
		auto sound = Sounds.find(name);
		if (sound != Sounds.end() && sound->second == soundIndex)
		{
			auto speed = std::floor(ball->Speed / vpx_rules::VpSpeed);
			return std::min(1.0f, speed * speed / 2000 * 3); // the recordings are already made softer
		}
	}
	return 1.0f;
}

bool addams::Handle(MessageCode code, TPinballComponent* cmp)
{
	if (!Table || !Board)
		return false;
	if (!cmp || !cmp->GroupName || code != MessageCode::ControlCollision)
		return true;
	std::string name = cmp->GroupName;
	if (name == "Drain")
	{
		Outhole++;
		Note("drained");
		return true;
	}
	auto touch = Touches.find(name);
	if (touch != Touches.end())
		Board->Pulse(touch->second);
	return true;
}

bool addams::TableHandler(MessageCode code)
{
	if (!Table || !Board)
		return false;
	switch (code)
	{
	case MessageCode::NewGame:
	{
		if (Playing || Trough < BallsInMachine) // the engine has taken the balls off the table
			SwitchOn();
		Table->PlayerCount = std::min(Table->PlayerCount, 4);
		// free play: the coins fall in silence. Four make three credits
		Board->Quiet = true;
		for (int coin = 0; coin < (Table->PlayerCount > 3 ? 8 : 4); coin++)
		{
			Board->Cabinet(0, true);
			RunBoard(0.08f);
			Board->Cabinet(0, false);
			RunBoard(0.4f);
		}
		Board->Quiet = false;
		Board->Speaker.PowerOn();
		StartsLeft = Table->PlayerCount;
		StartIn = 0.5f;
		ShownBall = ShownPlayer = -1;
		Note("new game, players " + std::to_string(Table->PlayerCount));
		break;
	}
	case MessageCode::StartGamePlayer1:
		ShowLamps(true); // the engine has just put every light out
		ShowFlashers(true);
		ShownBall = -1;
		break;
	case MessageCode::GameOver:
		SaveSettings();
		break;
	default:
		break;
	}
	return true;
}
