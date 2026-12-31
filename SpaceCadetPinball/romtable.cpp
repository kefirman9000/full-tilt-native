// See romtable.h. Coordinates are the Visual Pinball table's

#include "pch.h"
#include "romtable.h"

#include "control.h"
#include "ft_log.h"
#include "gdrv.h"
#include "loader.h"
#include "machine.h"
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

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	constexpr float Scale = 0.012f;
	constexpr float Gravity = 18175.0f; // 1.8175 per 10 ms squared, in units a second squared
	constexpr float Slope = 0.1132f;    // sin 6.5 degrees

	struct Spot
	{
		float X, Y, Z;
		Spot(float x = 0, float y = 0, float z = 0) : X(x), Y(y), Z(z) {}
	};

	// ---- what the wiring file says ----

	struct Goal // what becomes of a ball: on to another way, back onto a playfield, or held
	{
		enum { None, Rail, Fork, Drop, Hold, Store } What = None;
		std::string Name, Other;   // Rail, Hold; Fork: with the coil on, with it off
		int Coil = 0;
		float X = 0, Y = 1, Speed = 0, Spread = 0; // Drop: direction; how fast: at most this, or if fixed exactly this
		bool Fixed = false;
		int Level = 0;
	};
	struct Rail // a way off the playfield: a ball on it is moved along its middle line, with the table's gravity
	{
		std::string Name;
		std::vector<Spot> Points;
		struct Contact { int Number; float X, Y; bool Metal; float At; };
		std::vector<Contact> Switches;
		Goal Then;
		float Least = 0; // the speed it keeps at least
		std::vector<float> At;
	};
	struct Mouth { std::string Way; float Ax, Ay, Bx, By; int Level; };      // entered from the right of A->B, seen from above
	// something that is so while a coil is on (34), or off (!34), or while a motor is between two of its steps (bridge:3-6)
	struct State
	{
		int Coil = 0;
		std::string Motor;
		float From = 0, To = 0;
		bool Not = false;
	};
	struct Hole { std::string Way; float X, Y, Reach; int Level, Number; State When; };  // Number: a switch it closes for a moment
	struct Zone { int Number; float X, Y, Reach; int Level; };
	struct Holder { int Number; Spot At; int Coil; State Open; Goal Then; std::string Next; TBall* Ball; float Since, Wait; };
	struct Magnet { int Coil; float X, Y, Size, Strength; int Level; bool Grab, Once, On; };
	struct Exit { int Level; float Ax, Ay, Bx, By; Goal Then; };             // an upper playfield's edge

	struct Wiring
	{
		std::string Title, Board = "wpc", Cpu, Display;
		std::vector<std::string> Sound;
		std::vector<int> Optos, Closed, Trough;
		std::map<std::string, int> Touches;
		std::vector<std::pair<std::string, std::string>> Flippers; // place or coil, part
		std::map<std::string, Rail> Rails;
		std::map<std::string, Holder> Holders;
		std::vector<Mouth> Mouths;
		std::vector<Hole> Holes;
		std::vector<Zone> Zones;
		std::vector<Magnet> Magnets;
		std::vector<Exit> Exits;
		std::vector<Spot> Pen;     // the outline of the part where they live
		struct Push { float X, Y, Reach, Dx, Dy, Speed; };
		std::vector<Push> Pushes;  // where a ball at rest rolls off
		std::vector<Spot> Loose;   // balls that live in a closed off part of the playfield, besides those in play
		struct DropTarget { std::string Name; int Number, Up, Down; bool Fallen; };
		std::vector<DropTarget> Drops;
		struct Spinner { int Number; float Ax, Ay, Bx, By; float Turns, In; };
		std::vector<Spinner> Spinners;
		struct Turn { int Coil; std::string Name; float At; int Shown; };
		std::vector<Turn> Turns;                                   // a part that swings while a coil is on
		struct Captive { std::string Name; int Near, Far; float Hard; };
		std::vector<Captive> Captives;                             // a caught ball: hit hard enough it reaches the far switch
		std::vector<float> Heights{0};
		std::vector<Spot> Floor;   // the upper playfield's outline
		Goal Fall;                 // what becomes of a ball that leaves it, exits apart
		std::vector<std::pair<State, std::string>> OnParts, OffParts; // walls that are there while a coil is on, or off
		std::vector<std::pair<State, std::string>> Shows;           // coil -> part with two pictures, or one
		std::vector<std::pair<State, int>> Follows;                 // switches that a mechanism closes
		struct Motor { int Coil; float Seconds; int Steps; float At; };
		std::map<std::string, Motor> Motors;                        // go round while their coil is on
		std::map<int, std::string> CoilSounds;
		int Balls = 3, Outhole = 0, OutholeCoil = 0, ServeCoil = 0, Lane = 0, MetalBall = 0;
		int ServeSwitch = 0;        // closes for a moment while a ball is served
		float Volume = 1;           // of the sound board
		int LaunchButton = 0;       // the switch of a button in the plunger's place
		int LaunchCoil = 0;         // shoots the ball out of the plunger lane
		float LaunchSpeed = 0;
		int AutoCoil = 0;           // with it on, a served ball goes to the holder AutoHold
		std::string AutoHold;
		float DrainY = 0, DrainRight = 0;
		int RamInGame = 0, RamPlayer = 0, RamBall = 0, RamScore = 0, ScoreBytes = 6;
		// Twilight Zone's clock and gumball machine
		int ClockForward = 0, ClockBack = 0;
		int StoreCoil = 0, StoreTurns = 0, StoreStart = 0;
		std::string StoreOut;
		float Wide = 0, High = 0;
	} W;

	// ---- state ----

	TPinballTable* Table = nullptr;
	std::unique_ptr<Machine> Board;
	std::map<std::string, TPinballComponent*> Parts;
	std::map<std::string, int> Sounds;
	std::vector<std::pair<int, TLight*>> Lamps, Flashers;
	std::vector<int> LampShown, FlasherShown;

	struct Rider { TBall* Ball; const Rail* Way; float At, Speed; };
	std::vector<Rider> Riders;
	std::map<TBall*, float> NotBefore; // a ball just let go is not caught again at once
	std::map<TBall*, Spot> Before;     // where each ball was at the last update
	std::map<TBall*, Spot> LooseBalls; // and where they lay at first
	std::set<TBall*> White;            // Twilight Zone's ceramic ball: no magnet pulls it, some switches don't feel it
	std::deque<bool> Trough, Store;    // true: the white one. The trough's front is the one served next
	std::deque<bool> Outhole;
	float TroughMoves, OutholeKick, ServeIn, StoreTurn;
	bool ServeWhite, OutWhite;
	int StartsLeft;
	float StartIn;
	bool Playing, WasPlaying;
	float LampIn, DisplayIn, MissingFor, NudgeAge;
	std::map<std::string, bool> FlippersUp;
	int ShownBall, ShownPlayer;
	float ClockAt; // minutes, 0..720
	int ClockShown;
	std::map<std::string, bool> PartState;

	float Random() { return RandFloat() * 2 - 1; }

	void Note(const std::string& what)
	{
		if (pb::DevDebug)
			ftlog::Line("Machine: " + what);
	}

	void Play(const std::string& name, TPinballComponent* source = nullptr)
	{
		auto it = Sounds.find("snd_" + name);
		if (it != Sounds.end())
			loader::play_sound(it->second, source, "romtable");
	}

	vector2 World(float x, float y) { return {(W.Wide / 2 - x) * Scale, (y - W.High / 2) * Scale}; }

	Spot OnTable(const TBall* ball)
	{
		return {W.Wide / 2 - ball->Position.X / Scale, ball->Position.Y / Scale + W.High / 2, 0};
	}

	int LevelOf(const TBall* ball) { return ball->CollisionMask == 2 ? 1 : 0; }

	// ---- reading the wiring file ----

	std::string FileName()
	{
		auto name = pb::DatFileName;
		auto dot = name.find_last_of('.');
		return pb::make_path_name(name.substr(0, dot) + ".WIR");
	}

	bool ReadGoal(std::istringstream& in, Goal& goal)
	{
		std::string word;
		if (!(in >> word))
			return false;
		if (word == "rail" || word == "hold")
		{
			goal.What = word == "rail" ? Goal::Rail : Goal::Hold;
			return static_cast<bool>(in >> goal.Name);
		}
		if (word == "fork")
		{
			goal.What = Goal::Fork;
			return static_cast<bool>(in >> goal.Coil >> goal.Name >> goal.Other);
		}
		if (word == "store")
		{
			goal.What = Goal::Store;
			return true;
		}
		if (word == "drop" || word == "kick") // dx dy speed level spread
		{
			goal.What = Goal::Drop;
			goal.Fixed = word == "kick";
			if (!(in >> goal.X >> goal.Y >> goal.Speed))
				return false;
			in >> goal.Level >> goal.Spread;
			return true;
		}
		return false;
	}

	bool ReadState(std::istringstream& in, State& state)
	{
		std::string word;
		if (!(in >> word))
			return false;
		if (word[0] == '!')
		{
			state.Not = true;
			word.erase(0, 1);
		}
		auto colon = word.find(':'), dash = word.find('-');
		if (colon == std::string::npos)
			return (state.Coil = std::atoi(word.c_str())) > 0;
		state.Motor = word.substr(0, colon);
		if (dash == std::string::npos || !W.Motors.count(state.Motor))
			return false;
		state.From = static_cast<float>(std::atof(word.c_str() + colon + 1));
		state.To = static_cast<float>(std::atof(word.c_str() + dash + 1));
		return true;
	}

	bool Is(const State& state)
	{
		bool so;
		if (state.Motor.empty())
			so = Board->Coil(state.Coil);
		else
		{
			float at = W.Motors[state.Motor].At;
			so = at >= state.From && at < state.To;
		}
		return so != state.Not;
	}

	bool ReadLine(const std::string& line)
	{
		std::istringstream in(line);
		std::string key, name;
		int n;
		if (!(in >> key) || key[0] == '#')
			return true;
		if (key == "title")
		{
			std::getline(in >> std::ws, W.Title);
			return true;
		}
		if (key == "size")
			return static_cast<bool>(in >> W.Wide >> W.High);
		if (key == "board")
			return static_cast<bool>(in >> W.Board);
		if (key == "cpu")
			return static_cast<bool>(in >> W.Cpu);
		if (key == "display")
			return static_cast<bool>(in >> W.Display);
		if (key == "sound")
		{
			while (in >> name)
				W.Sound.push_back(name);
			return !W.Sound.empty();
		}
		if (key == "opto" || key == "closed" || key == "trough")
		{
			auto& list = key == "opto" ? W.Optos : key == "closed" ? W.Closed : W.Trough;
			while (in >> n)
				list.push_back(n);
			return true;
		}
		if (key == "ram")
		{
			bool good = static_cast<bool>(in >> std::hex >> W.RamInGame >> W.RamPlayer >> W.RamBall >> W.RamScore);
			if (in >> n)
				W.ScoreBytes = n;
			return good;
		}
		if (key == "balls")
			return static_cast<bool>(in >> W.Balls);
		if (key == "outhole")
			return static_cast<bool>(in >> W.Outhole >> W.OutholeCoil);
		if (key == "serve")
		{
			bool good = static_cast<bool>(in >> W.ServeCoil);
			in >> W.ServeSwitch;
			return good;
		}
		if (key == "launch")
			return static_cast<bool>(in >> W.LaunchCoil >> W.LaunchSpeed);
		if (key == "drop") // drop PART switch resetcoil [tripcoil]
		{
			Wiring::DropTarget d{};
			bool good = static_cast<bool>(in >> d.Name >> d.Number >> d.Up);
			in >> d.Down;
			W.Drops.push_back(d);
			return good;
		}
		if (key == "spinner") // spinner switch ax ay bx by
		{
			Wiring::Spinner p{};
			bool good = static_cast<bool>(in >> p.Number >> p.Ax >> p.Ay >> p.Bx >> p.By);
			W.Spinners.push_back(p);
			return good;
		}
		if (key == "turn") // turn coil PART
		{
			Wiring::Turn t{};
			t.Shown = -1;
			bool good = static_cast<bool>(in >> t.Coil >> t.Name);
			W.Turns.push_back(t);
			return good;
		}
		if (key == "captive") // captive PART near far speed
		{
			Wiring::Captive c{};
			bool good = static_cast<bool>(in >> c.Name >> c.Near >> c.Far >> c.Hard);
			W.Captives.push_back(c);
			return good;
		}
		if (key == "volume")
			return static_cast<bool>(in >> W.Volume);
		if (key == "launchbutton")
			return static_cast<bool>(in >> W.LaunchButton);
		if (key == "servehold")
			return static_cast<bool>(in >> W.AutoCoil >> W.AutoHold);
		if (key == "lane")
			return static_cast<bool>(in >> W.Lane);
		if (key == "metalball")
			return static_cast<bool>(in >> W.MetalBall);
		if (key == "drain")
			return static_cast<bool>(in >> W.DrainY >> W.DrainRight);
		if (key == "level")
		{
			float z;
			if (!(in >> n >> z) || n < 0 || n > 1)
				return false;
			W.Heights.resize(std::max<size_t>(W.Heights.size(), n + 1));
			W.Heights[n] = z;
			return true;
		}
		if (key == "floor")
		{
			Spot p;
			in >> n;
			while (in >> p.X >> p.Y)
				W.Floor.push_back(p);
			return W.Floor.size() > 2;
		}
		if (key == "fall") // fall level GOAL...
			return static_cast<bool>(in >> n) && ReadGoal(in, W.Fall);
		if (key == "touch")
		{
			if (!(in >> name >> n))
				return false;
			W.Touches[name] = n;
			return true;
		}
		if (key == "flipper") // lowerright, lowerleft, upperright, upperleft (WPC) or coilN
		{
			std::string part;
			if (!(in >> name >> part))
				return false;
			W.Flippers.emplace_back(name, part);
			return true;
		}
		if (key == "zone")
		{
			Zone zone{};
			bool good = static_cast<bool>(in >> zone.Number >> zone.X >> zone.Y >> zone.Reach);
			in >> zone.Level;
			W.Zones.push_back(zone);
			return good;
		}
		if (key == "rail") // rail NAME least GOAL...
		{
			Rail rail;
			if (!(in >> rail.Name >> rail.Least) || !ReadGoal(in, rail.Then))
				return false;
			W.Rails[rail.Name] = rail;
			return true;
		}
		if (key == "points") // points NAME x y z x y z ...
		{
			Spot p;
			if (!(in >> name) || !W.Rails.count(name))
				return false;
			while (in >> p.X >> p.Y >> p.Z)
				W.Rails[name].Points.push_back(p);
			return W.Rails[name].Points.size() > 1;
		}
		if (key == "contact") // contact NAME switch x y [metal]
		{
			Rail::Contact c{};
			if (!(in >> name >> c.Number >> c.X >> c.Y) || !W.Rails.count(name))
				return false;
			c.Metal = static_cast<bool>(in >> key);
			W.Rails[name].Switches.push_back(c);
			return true;
		}
		if (key == "mouth") // mouth RAIL ax ay bx by [level]
		{
			Mouth m{};
			bool good = static_cast<bool>(in >> m.Way >> m.Ax >> m.Ay >> m.Bx >> m.By);
			in >> m.Level;
			W.Mouths.push_back(m);
			return good;
		}
		if (key == "hole") // hole RAIL x y reach [level switch]
		{
			Hole h{};
			bool good = static_cast<bool>(in >> h.Way >> h.X >> h.Y >> h.Reach);
			if (in >> h.Level >> h.Number)
				if (!ReadState(in, h.When) && !in.eof())
					return false;
			W.Holes.push_back(h);
			return good;
		}
		if (key == "hold") // hold NAME switch x y z coil GOAL...
		{
			Holder h{};
			std::string coil;
			if (!(in >> name >> h.Number >> h.At.X >> h.At.Y >> h.At.Z >> coil) || !ReadGoal(in, h.Then))
				return false;
			if (coil[0] == '!') // a post that a coil holds up: open while it is off
			{
				std::istringstream word(coil);
				if (!ReadState(word, h.Open))
					return false;
			}
			else
				h.Coil = std::atoi(coil.c_str());
			W.Holders[name] = h;
			return true;
		}
		if (key == "behind") // behind NAME NEXT: a ball in NAME rolls on to NEXT as soon as that is free
			return static_cast<bool>(in >> name) && W.Holders.count(name) && static_cast<bool>(in >> W.Holders[name].Next);
		if (key == "after") // after NAME seconds: a ball in NAME is let go by itself after that time
			return static_cast<bool>(in >> name) && W.Holders.count(name) && static_cast<bool>(in >> W.Holders[name].Wait);
		if (key == "pen") // pen x y x y ...
		{
			Spot p;
			while (in >> p.X >> p.Y)
				W.Pen.push_back(p);
			return W.Pen.size() > 2;
		}
		if (key == "push") // push x y reach dx dy speed
		{
			Wiring::Push p{};
			bool good = static_cast<bool>(in >> p.X >> p.Y >> p.Reach >> p.Dx >> p.Dy >> p.Speed);
			W.Pushes.push_back(p);
			return good;
		}
		if (key == "loose") // loose x y
		{
			Spot p;
			bool good = static_cast<bool>(in >> p.X >> p.Y);
			W.Loose.push_back(p);
			return good;
		}
		if (key == "magnet") // magnet coil x y size strength level grab|once
		{
			Magnet m{};
			if (!(in >> m.Coil >> m.X >> m.Y >> m.Size >> m.Strength >> m.Level >> name))
				return false;
			m.Grab = name == "grab";
			m.Once = name == "once";
			W.Magnets.push_back(m);
			return true;
		}
		if (key == "exit") // exit level ax ay bx by GOAL...
		{
			Exit e{};
			if (!(in >> e.Level >> e.Ax >> e.Ay >> e.Bx >> e.By) || !ReadGoal(in, e.Then))
				return false;
			W.Exits.push_back(e);
			return true;
		}
		if (key == "wallon" || key == "walloff" || key == "show")
		{
			State when;
			if (!ReadState(in, when) || !(in >> name))
				return false;
			(key == "wallon" ? W.OnParts : key == "walloff" ? W.OffParts : W.Shows).emplace_back(when, name);
			return true;
		}
		if (key == "motor") // motor NAME coil seconds steps
		{
			Wiring::Motor m{};
			if (!(in >> name >> m.Coil >> m.Seconds >> m.Steps) || m.Seconds <= 0 || m.Steps < 1)
				return false;
			W.Motors[name] = m;
			return true;
		}
		if (key == "follow") // follow STATE switch
		{
			State when;
			if (!ReadState(in, when) || !(in >> n))
				return false;
			W.Follows.emplace_back(when, n);
			return true;
		}
		if (key == "coilsound")
		{
			if (!(in >> n >> name))
				return false;
			W.CoilSounds[n] = name;
			return true;
		}
		if (key == "clock")
			return static_cast<bool>(in >> W.ClockForward >> W.ClockBack);
		if (key == "store") // store motor turnswitch balls RAIL
			return static_cast<bool>(in >> W.StoreCoil >> W.StoreTurns >> W.StoreStart >> W.StoreOut);
		return false;
	}

	float Length(const Spot& a, const Spot& b)
	{
		return std::sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y) + (a.Z - b.Z) * (a.Z - b.Z));
	}

	void Measure(Rail& rail)
	{
		rail.At.assign(1, 0.0f);
		for (size_t k = 1; k < rail.Points.size(); k++)
			rail.At.push_back(rail.At.back() + Length(rail.Points[k - 1], rail.Points[k]));
		for (auto& sw : rail.Switches) // the nearest place on the way
		{
			float best = 1e9f;
			for (size_t k = 1; k < rail.Points.size(); k++)
			{
				auto &a = rail.Points[k - 1], &b = rail.Points[k];
				float dx = b.X - a.X, dy = b.Y - a.Y, len = dx * dx + dy * dy;
				float t = len > 0 ? Clamp(((sw.X - a.X) * dx + (sw.Y - a.Y) * dy) / len, 0.0f, 1.0f) : 0;
				float d = std::hypot(a.X + t * dx - sw.X, a.Y + t * dy - sw.Y);
				if (d < best)
				{
					best = d;
					sw.At = rail.At[k - 1] + t * (rail.At[k] - rail.At[k - 1]);
				}
			}
		}
	}

	bool Known(const Goal& goal)
	{
		switch (goal.What)
		{
		case Goal::Rail: return W.Rails.count(goal.Name) > 0;
		case Goal::Fork: return W.Rails.count(goal.Name) && W.Rails.count(goal.Other);
		case Goal::Hold: return W.Holders.count(goal.Name) > 0;
		default: return true;
		}
	}

	bool ReadWiring()
	{
		W = Wiring();
		std::ifstream file(FileName());
		if (!file)
			return false;
		std::string line;
		int number = 0;
		bool good = true;
		auto complain = [&](const std::string& what)
		{
			ftlog::Line("Machine: the wiring file is wrong: " + what);
			good = false;
		};
		while (std::getline(file, line))
		{
			number++;
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			if (!ReadLine(line))
				complain("line " + std::to_string(number) + ": " + line);
		}
		for (auto& rail : W.Rails)
		{
			if (rail.second.Points.size() < 2)
				complain("no points for " + rail.first);
			else
				Measure(rail.second);
			if (!Known(rail.second.Then))
				complain(rail.first + " leads to something unknown");
		}
		for (auto& hold : W.Holders)
			if (!Known(hold.second.Then) || (!hold.second.Next.empty() && !W.Holders.count(hold.second.Next)))
				complain(hold.first + " leads to something unknown");
		for (auto& mouth : W.Mouths)
			if (!W.Rails.count(mouth.Way))
				complain("mouth of " + mouth.Way);
		for (auto& hole : W.Holes)
			if (!W.Rails.count(hole.Way))
				complain("hole of " + hole.Way);
		for (auto& exit : W.Exits)
			if (!Known(exit.Then))
				complain("an exit leads to something unknown");
		if (!Known(W.Fall))
			complain("the upper playfield's edge leads to something unknown");
		if (W.StoreCoil && !W.Rails.count(W.StoreOut))
			complain("the store leads to something unknown");
		if (W.Cpu.empty() || W.Sound.empty() || W.Wide <= 0 || W.High <= 0)
			complain("cpu, sound or size is missing");
		return good;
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
			ftlog::Line("Machine: no sound from the machine's sound board (the audio device's format)");
			return;
		}
		Board->SetRate(MixRate);
		Mix_SetPostMix(MixIn, nullptr);
	}

	void SendSound()
	{
		auto& made = Board->Sound();
		if (pb::DevDebug && getenv("ROM_WAV")) // development: what the sound board plays, as raw floats
		{
			static auto file = fopen(getenv("ROM_WAV"), "wb");
			if (file)
				fwrite(made.data(), sizeof made[0], made.size(), file);
		}
		if (MixRate)
		{
			RingVolume = options::Options.Sounds ? static_cast<int>(options::Options.SoundVolume) : 0;
			auto in = RingIn.load();
			auto waiting = in - RingOut.load();
			size_t room = static_cast<size_t>(MixRate * 0.12f); // never further behind than this
			size_t skip = waiting + made.size() > room ? std::min(made.size(), waiting + made.size() - room) : 0;
			for (size_t k = skip; k < made.size(); k++)
				Ring[in++ % RingSize] = made[k] * W.Volume;
			RingIn = in;
		}
		made.clear();
	}

	// ---- balls ----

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

	void Release(TBall* ball, const Spot& spot, float dx, float dy, float speed, int level) // back onto one
	{
		level = std::min(level, static_cast<int>(W.Heights.size()) - 1);
		PutAt(ball, {spot.X, spot.Y, W.Heights[level]});
		ball->CollisionComp = nullptr;
		ball->CollisionMask = 1 << level;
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

	const Rail* FindRail(const std::string& name)
	{
		auto it = W.Rails.find(name);
		return it == W.Rails.end() ? nullptr : &it->second;
	}

	void Ride(TBall* ball, const Rail* rail, float speed)
	{
		Take(ball);
		Riders.push_back({ball, rail, 0, speed});
		PutAt(ball, rail->Points[0]);
		Play("on_" + rail->Name, ball);
		Note("ball on " + rail->Name + " at " + std::to_string(static_cast<int>(speed)));
	}

	bool Hold(const std::string& name, TBall* ball)
	{
		auto& hold = W.Holders[name];
		if (hold.Ball)
			return false;
		Take(ball);
		hold.Ball = ball;
		hold.Since = pb::time_now;
		PutAt(ball, hold.At);
		if (hold.Number)
			Board->Switch(hold.Number, true);
		Note("ball held in " + name);
		return true;
	}

	void Forget(TBall* ball) // off the table altogether
	{
		ball->Disable();
		ball->CollisionComp = nullptr;
		White.erase(ball);
	}

	// speed: what it brings along. false: it cannot go there yet
	bool Send(TBall* ball, const Goal& goal, const Spot& from, float speed)
	{
		switch (goal.What)
		{
		case Goal::Rail:
			Ride(ball, FindRail(goal.Name), speed);
			return true;
		case Goal::Fork:
			Ride(ball, FindRail(Board->Coil(goal.Coil) ? goal.Name : goal.Other), speed);
			return true;
		case Goal::Hold:
			return Hold(goal.Name, ball);
		case Goal::Store:
			Store.push_back(White.count(ball) > 0);
			Forget(ball);
			Note("ball stored, " + std::to_string(Store.size()) + " there");
			return true;
		case Goal::Drop:
		{
			float turn = Random() * goal.Spread;
			float fast = goal.Fixed ? goal.Speed * (1 + 0.1f * Random()) : std::min(std::max(speed, 150.0f), goal.Speed);
			Play(goal.Fixed ? "hole_out" : "drop", ball);
			Release(ball, from, goal.X * std::cos(turn) - goal.Y * std::sin(turn), goal.X * std::sin(turn) + goal.Y * std::cos(turn),
			        fast, goal.Level);
			return true;
		}
		default:
			return false;
		}
	}

	void MoveRiders(float seconds)
	{
		for (size_t k = 0; k < Riders.size();)
		{
			auto rider = Riders[k];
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
			bool white = White.count(rider.Ball) > 0;
			for (auto& sw : rail.Switches)
				if ((from < sw.At) != (rider.At < sw.At) && !(sw.Metal && white))
					Board->Pulse(sw.Number);
			if (rider.At < 0) // it did not make it: back down
			{
				auto n = rail.Points[1], m = rail.Points[0];
				float len = std::max(std::hypot(m.X - n.X, m.Y - n.Y), 0.01f);
				Note("rolls back from " + rail.Name);
				Riders.erase(Riders.begin() + k);
				Release(rider.Ball, m, (m.X - n.X) / len, (m.Y - n.Y) / len, std::min(-rider.Speed, 2500.0f), 0);
				continue;
			}
			if (rider.At >= rail.At.back())
			{
				Riders.erase(Riders.begin() + k); // sending it on may add it again
				auto waiting = rider;
				waiting.At = rail.At.back();
				if (Send(rider.Ball, rail.Then, rail.Points.back(), rider.Speed))
					continue;
				Riders.insert(Riders.begin() + k, waiting);
				Riders[k].Speed = 0;
				PutAt(rider.Ball, rail.Points.back());
				k++;
				continue;
			}
			Riders[k] = rider;
			part = 1;
			while (part + 1 < rail.At.size() && rail.At[part] <= rider.At)
				part++;
			float t = (rider.At - rail.At[part - 1]) / std::max(rail.At[part] - rail.At[part - 1], 0.01f);
			auto &p = rail.Points[part - 1], &q = rail.Points[part];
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

	// has a ball gone over the line A-B from its right to its left, seen from above
	bool Crossed(const Spot& was, const Spot& now, float ax, float ay, float bx, float by)
	{
		auto side = [](float px, float py, float qx, float qy, float x, float y) { return (qx - px) * (y - py) - (qy - py) * (x - px); };
		if (side(ax, ay, bx, by, was.X, was.Y) <= 0 || side(ax, ay, bx, by, now.X, now.Y) > 0)
			return false;
		return (side(was.X, was.Y, now.X, now.Y, ax, ay) > 0) != (side(was.X, was.Y, now.X, now.Y, bx, by) > 0);
	}

	bool Inside(const std::vector<Spot>& outline, float x, float y)
	{
		bool inside = false;
		for (size_t k = 0, j = outline.size() - 1; k < outline.size(); j = k++)
		{
			auto &a = outline[k], &b = outline[j];
			if ((a.Y > y) != (b.Y > y) && x < (b.X - a.X) * (y - a.Y) / (b.Y - a.Y) + a.X)
				inside = !inside;
		}
		return inside;
	}

	bool OnFloor(float x, float y) { return Inside(W.Floor, x, y); }

	bool Catch(TBall* ball, const Spot& was, const Spot& now, int level, float speed) // into a ramp, a hole, or off its level
	{
		for (auto& mouth : W.Mouths)
		{
			if (mouth.Level != level || !Crossed(was, now, mouth.Ax, mouth.Ay, mouth.Bx, mouth.By))
				continue;
			auto rail = FindRail(mouth.Way);
			auto &a = rail->Points[0], &b = rail->Points[1];
			float len = std::max(std::hypot(b.X - a.X, b.Y - a.Y), 0.01f);
			// only the speed up the ramp counts; the rest is lost on its sides (APPROXIMATION)
			float along = (-ball->Direction.X * (b.X - a.X) + ball->Direction.Y * (b.Y - a.Y)) / len;
			Ride(ball, rail, speed * (0.35f + 0.65f * std::max(along, 0.0f)));
			return true;
		}
		bool fresh = NotBefore[ball] > pb::time_now; // just thrown out of a hole: not into it again
		for (auto& hole : W.Holes)
			if (!fresh && hole.Level == level && ((!hole.When.Coil && hole.When.Motor.empty()) || Is(hole.When)) && Nearest(was, now, hole.X, hole.Y) < hole.Reach)
			{
				if (hole.Number)
					Board->Pulse(hole.Number);
				Play("hole_in", ball);
				Ride(ball, FindRail(hole.Way), 500);
				return true;
			}
		for (auto& exit : W.Exits)
			if (exit.Level == level && Crossed(was, now, exit.Ax, exit.Ay, exit.Bx, exit.By))
				return Send(ball, exit.Then, now, speed);
		if (level && W.Fall.What != Goal::None && OnFloor(was.X, was.Y) && !OnFloor(now.X, now.Y))
			return Send(ball, W.Fall, now, speed);
		return false;
	}

	bool InLane(const TBall* ball)
	{
		auto rest = Table->PlungerPosition;
		return std::fabs(ball->Position.X - rest.X) < 0.4f && ball->Position.Y > rest.Y - 0.6f;
	}

	void WatchPlayfield()
	{
		std::map<int, bool> closed;
		for (auto& zone : W.Zones)
			closed[zone.Number] = false;
		bool inLane = false;
		auto balls = Table->BallList; // a ball may be added meanwhile
		for (auto ball : balls)
		{
			if (!ball->ActiveFlag || ball->CollisionComp || (ball->CollisionMask != 1 && ball->CollisionMask != 2))
				continue;
			auto now = OnTable(ball);
			auto found = Before.find(ball);
			auto was = found == Before.end() || Length(found->second, now) > 200 ? now : found->second;
			Before[ball] = now;
			int level = LevelOf(ball);
			if (level)
				ball->Position.Z = W.Heights[level] * Scale + ball->Radius;
			float speed = ball->Speed / Scale;
			if (level == 0 && now.Y > W.DrainY && now.X < W.DrainRight && !LooseBalls.count(ball)) // past the drain's line at its very end
			{
				Outhole.push_back(White.count(ball) > 0);
				Forget(ball);
				Play("drain");
				continue;
			}
			for (auto& zone : W.Zones)
				if (zone.Level == level && Nearest(was, now, zone.X, zone.Y) < zone.Reach)
					closed[zone.Number] = true;
			inLane |= level == 0 && InLane(ball);
			for (auto& spinner : W.Spinners)
				if (level == 0 && (Crossed(was, now, spinner.Ax, spinner.Ay, spinner.Bx, spinner.By) ||
				                   Crossed(was, now, spinner.Bx, spinner.By, spinner.Ax, spinner.Ay)))
					spinner.Turns = std::max(spinner.Turns, std::min(speed / 220, 14.0f)); // by feel (APPROXIMATION)
			Catch(ball, was, now, level, speed);
		}
		for (auto& zone : closed)
			if (zone.second)
				Board->Pulse(zone.first, 0.03); // stays closed while the ball is there
		if (W.Lane)
			Board->Switch(W.Lane, inLane);
	}

	void Magnets(float seconds) // cvpmMagnet of Visual Pinball's core.vbs
	{
		for (auto& magnet : W.Magnets)
		{
			bool on = Board->Coil(magnet.Coil), fresh = on && !magnet.On;
			magnet.On = on;
			if (!on || (magnet.Once && !fresh))
				continue;
			for (auto ball : Table->BallList)
			{
				if (!ball->ActiveFlag || ball->CollisionComp || LevelOf(ball) != magnet.Level || White.count(ball))
					continue;
				auto at = OnTable(ball);
				float dx = at.X - magnet.X, dy = at.Y - magnet.Y, away = std::max(std::hypot(dx, dy), 1.0f);
				if (away > magnet.Size)
					continue;
				if (magnet.Grab && away < 25 && ball->Speed / Scale < 2500)
				{
					Release(ball, {magnet.X, magnet.Y, 0}, 0, 1, 0, magnet.Level);
					NotBefore[ball] = 0;
					continue;
				}
				float ratio = away / (1.5f * magnet.Size);
				float force = magnet.Strength * std::exp(-0.2f / ratio) / (ratio * ratio * 56) * 1.5f; // per 10 ms
				float steps = magnet.Once ? 1 : seconds * 100;
				float vx = -ball->Direction.X * ball->Speed / Scale / 100, vy = ball->Direction.Y * ball->Speed / Scale / 100;
				float keep = std::pow(magnet.Grab ? 0.9f : 0.985f, steps); // it brakes a ball it is to hold, as the scripts help it to
				vx = (vx - dx * force / away * steps) * keep;
				vy = (vy - dy * force / away * steps) * keep;
				float fast = std::hypot(vx, vy);
				if (fast > 40)
				{
					vx *= 40 / fast;
					vy *= 40 / fast;
				}
				ball->Direction = {-vx, vy, 0};
				ball->Speed = maths::normalize_2d(ball->Direction) * Scale * 100;
				ball->LastActiveTime = pb::time_ticks;
				ball->StuckCounter = 0;
			}
		}
	}

	void PushOff()
	{
		for (auto& push : W.Pushes)
			for (auto ball : Table->BallList)
			{
				if (!ball->ActiveFlag || ball->CollisionComp || LevelOf(ball) || ball->Speed / Scale > 60)
					continue;
				auto at = OnTable(ball);
				if (std::hypot(at.X - push.X, at.Y - push.Y) < push.Reach)
					Release(ball, at, push.Dx, push.Dy, push.Speed, 0);
			}
	}

	int Accounted() // every ball that is somewhere
	{
		int count = static_cast<int>(Trough.size() + Outhole.size() + Store.size()) + (ServeIn > 0 ? 1 : 0) + (OutholeKick > 0 ? 1 : 0);
		for (auto ball : Table->BallList)
			count += ball->ActiveFlag && !LooseBalls.count(ball) ? 1 : 0;
		return count;
	}

	TBall* NewBall(const Spot& at, bool white)
	{
		auto ball = Table->AddBall(World(at.X, at.Y));
		if (!ball)
			return nullptr;
		NotBefore[ball] = 0;
		Before[ball] = at;
		if (white)
			White.insert(ball);
		else
			White.erase(ball);
		return ball;
	}

	void Balls(float seconds)
	{
		if (W.OutholeCoil && Board->TakeCoil(W.OutholeCoil) && !Outhole.empty() && OutholeKick <= 0)
		{
			OutWhite = Outhole.front();
			Outhole.pop_front();
			OutholeKick = 0.5f;
			Play("outhole");
		}
		if (!W.OutholeCoil && !Outhole.empty() && OutholeKick <= 0) // no such coil: they roll into the trough by themselves
		{
			OutWhite = Outhole.front();
			Outhole.pop_front();
			OutholeKick = 0.7f;
		}
		if (OutholeKick > 0 && (OutholeKick -= seconds) <= 0)
			Trough.push_back(OutWhite);
		if (Board->TakeCoil(W.ServeCoil) && !Trough.empty() && ServeIn <= 0)
		{
			ServeWhite = Trough.front();
			Trough.pop_front();
			TroughMoves = 0.35f;
			ServeIn = 0.45f;
			if (W.ServeSwitch)
				Board->Pulse(W.ServeSwitch, 0.1);
			Play("feed");
		}
		TroughMoves = std::max(0.0f, TroughMoves - seconds);
		if (ServeIn > 0 && (ServeIn -= seconds) <= 0)
		{
			bool aside = W.AutoCoil && Board->Coil(W.AutoCoil) && !W.Holders[W.AutoHold].Ball;
			auto rest = Table->PlungerPosition;
			if (!aside && Board->SwitchState(W.Lane))
				ServeIn = 0.3f; // one lies there still
			else if (auto ball = NewBall({W.Wide / 2 - rest.X / Scale, rest.Y / Scale + W.High / 2, 0}, ServeWhite))
			{
				if (aside)
					Hold(W.AutoHold, ball);
				Note(std::string("ball served") + (aside ? " to the kicker" : "") + (ServeWhite ? ", the white one" : ""));
			}
		}
		if (W.LaunchCoil && Board->TakeCoil(W.LaunchCoil))
			for (auto ball : Table->BallList)
				if (ball->ActiveFlag && !ball->CollisionComp && InLane(ball))
				{
					Release(ball, OnTable(ball), 0, -1, W.LaunchSpeed * (1 + 0.03f * Random()), 0);
					Play("hole_out", ball);
				}
		if (W.Outhole)
			Board->Switch(W.Outhole, !Outhole.empty());
		for (size_t k = 0; k < W.Trough.size(); k++)
			Board->Switch(W.Trough[k], Trough.size() > k && (k || TroughMoves <= 0));
		if (W.MetalBall)
			Board->Switch(W.MetalBall, !Trough.empty() && TroughMoves <= 0 && !Trough.front());
		// a ball the engine has taken off the table (a stuck one) comes back through the drain
		MissingFor = Accounted() < W.Balls ? MissingFor + seconds : 0;
		if (MissingFor > 1.0f)
		{
			std::string where;
			bool white = false;
			for (auto& last : Before)
				if (!last.first->ActiveFlag && !LooseBalls.count(last.first))
				{
					where += " " + std::to_string(static_cast<int>(last.second.X)) + "," + std::to_string(static_cast<int>(last.second.Y));
					white |= White.erase(last.first) > 0;
				}
			ftlog::Line("Machine: a ball was lost; put into the outhole. Last seen at" + where);
			Outhole.push_back(white);
			MissingFor = 0;
		}
		int active = 0;
		for (auto ball : Table->BallList)
			active += ball->ActiveFlag && !LooseBalls.count(ball) ? 1 : 0;
		Table->MultiballCount = active;
		if (active)
			Table->BallInDrainFlag = 0;
	}

	// The balls that live in their own part of the playfield. The engine may not take them for stuck ones, and one that is
	// gone all the same is put back
	void WatchLoose()
	{
		if (W.Loose.empty())
			return;
		if (!W.Pen.empty())
		{
			auto balls = Table->BallList;
			for (auto ball : balls)
			{
				if (!ball->ActiveFlag || ball->CollisionComp)
					continue;
				auto at = OnTable(ball);
				bool in = Inside(W.Pen, at.X, at.Y), loose = LooseBalls.count(ball) > 0;
				if (loose && !in)
				{
					// one resting in the gap between the posts stands out of it a little
					float nearest = 1e9f;
					for (size_t k = 0, j = W.Pen.size() - 1; k < W.Pen.size(); j = k++)
						nearest = std::min(nearest, Nearest(W.Pen[j], W.Pen[k], at.X, at.Y));
					if (nearest > 30)
					{
						Note("a loose ball got out at " + std::to_string(static_cast<int>(at.X)) + " " + std::to_string(static_cast<int>(at.Y)) + ", before " + std::to_string(static_cast<int>(Before[ball].X)) + " " + std::to_string(static_cast<int>(Before[ball].Y)));
						ball->HasGroupFlag = false;
						LooseBalls.erase(ball);
						Forget(ball);
					}
				}
				else if (!loose && in && ball->Speed / Scale < 100) // it lies among them: out again, at the end it is nearest to
				{
					Note("the ball in play got among the loose ones");
					Release(ball, {at.X > 350 ? 468.0f : 285.0f, at.X > 350 ? 745.0f : 785.0f, 0}, 0, 1, 200, 0);
				}
			}
		}
		std::vector<Spot> missing = W.Loose;
		for (auto it = LooseBalls.begin(); it != LooseBalls.end();)
		{
			auto ball = it->first;
			if (!ball->ActiveFlag)
			{
				Note("a loose ball was gone");
				ball->HasGroupFlag = false;
				it = LooseBalls.erase(it);
				continue;
			}
			ball->LastActiveTime = pb::time_ticks;
			ball->StuckCounter = 0;
			auto place = std::find_if(missing.begin(), missing.end(), [&](const Spot& p) { return p.X == it->second.X && p.Y == it->second.Y; });
			if (place != missing.end())
				missing.erase(place);
			++it;
		}
		for (auto& spot : missing)
			if (auto ball = NewBall(spot, false))
			{
				LooseBalls[ball] = spot;
				ball->HasGroupFlag = true; // to the engine: a part's own ball, neither in play nor stuck
			}
	}

	void SetDrop(Wiring::DropTarget& drop, bool fallen)
	{
		drop.Fallen = fallen;
		Board->Switch(drop.Number, fallen);
		if (auto part = Parts[drop.Name])
			part->ActiveFlag = !fallen;
		if (auto picture = Parts[drop.Name + "@"])
			picture->SpriteSet(fallen ? -1 : 0);
		Play(fallen ? "target_down" : "target_up");
	}

	void CoilsToParts()
	{
		if (pb::DevDebug)
		{
			static bool was[45];
			std::string on;
			for (int k = 1; k <= Board->LastCoil; k++)
			{
				if (W.Board == "wpc" && (k == W.ClockBack || k == W.ClockForward || k == 44 || (k > 28 && k < 37)))
					continue;
				if (std::any_of(Flashers.begin(), Flashers.end(), [&](const std::pair<int, TLight*>& f) { return f.first == k; }))
					continue;
				if (Board->Coil(k) && !was[k])
					on += " " + std::to_string(k);
				was[k] = Board->Coil(k);
			}
			if (!on.empty())
				Note("coils" + on);
			static std::set<int> closed;
			std::string shut;
			for (int k = 1; k <= Board->LastSwitch; k++)
			{
				bool now = k % 10 != 9 || W.Board != "wpc" ? Board->SwitchState(k) : false;
				if (now && !closed.count(k))
					shut += " " + std::to_string(k);
				if (now)
					closed.insert(k);
				else
					closed.erase(k);
			}
			if (!shut.empty())
				Note("switches" + shut);
		}
		for (auto& hold : W.Holders)
		{
			auto& h = hold.second;
			bool let = h.Coil && Board->TakeCoil(h.Coil);
			if (h.Open.Coil && h.Ball && pb::time_now - h.Since > 0.15f && Is(h.Open)) // long enough for its switch to be seen
				let = true;
			if (h.Wait > 0 && h.Ball && pb::time_now - h.Since > h.Wait)
				let = true;
			if (!let || !h.Ball)
				continue;
			auto ball = h.Ball;
			h.Ball = nullptr;
			if (h.Number)
				Board->Switch(h.Number, false);
			Play(Sounds.count("snd_out_" + hold.first) ? "out_" + hold.first : "hole_out", ball);
			if (!Send(ball, h.Then, h.At, 2500))
				Hold(hold.first, ball);
		}
		for (auto& hold : W.Holders) // the balls behind it roll on
		{
			auto& h = hold.second;
			if (!h.Ball || h.Next.empty() || W.Holders[h.Next].Ball || pb::time_now - h.Since < 0.2f)
				continue;
			auto ball = h.Ball;
			h.Ball = nullptr;
			if (h.Number)
				Board->Switch(h.Number, false);
			Hold(h.Next, ball);
		}
		for (auto& sound : W.CoilSounds)
			if (Board->TakeCoil(sound.first))
				Play(sound.second);
		for (auto& follow : W.Follows)
			Board->Switch(follow.second, Is(follow.first));
		auto set = [&](const std::vector<std::pair<State, std::string>>& parts, bool when)
		{
			for (auto& part : parts)
				if (auto p = Parts[part.second])
					p->ActiveFlag = Is(part.first) == when;
		};
		set(W.OnParts, true);
		set(W.OffParts, false);
		for (auto& show : W.Shows)
		{
			bool on = Is(show.first);
			auto known = PartState.find(show.second);
			if (known != PartState.end() && known->second == on)
				continue;
			PartState[show.second] = on;
			if (auto p = Parts[show.second])
				p->SpriteSet(p->ListBitmap && p->ListBitmap->size() > 1 ? on ? 1 : 0 : on ? 0 : -1);
		}
	}

	void MoveParts(float seconds) // drop targets, spinners, swinging parts
	{
		for (auto& motor : W.Motors)
		{
			auto& m = motor.second;
			if (Board->CoilNow(m.Coil))
				m.At = std::fmod(m.At + seconds * m.Steps / m.Seconds, static_cast<float>(m.Steps));
		}
		std::set<int> up, down;
		for (auto& drop : W.Drops)
		{
			if (!up.count(drop.Up) && Board->TakeCoil(drop.Up))
				up.insert(drop.Up);
			if (drop.Down && !down.count(drop.Down) && Board->TakeCoil(drop.Down))
				down.insert(drop.Down);
		}
		for (auto& drop : W.Drops)
			if (up.count(drop.Up))
				SetDrop(drop, false);
			else if (down.count(drop.Down))
				SetDrop(drop, true);
		for (auto& spinner : W.Spinners)
			if (spinner.Turns >= 1 && (spinner.In -= seconds) <= 0)
			{
				Board->Pulse(spinner.Number, 0.03);
				Play("spinner");
				spinner.Turns -= 1;
				spinner.In = 0.06f + 0.10f / spinner.Turns;
			}
		for (auto& turn : W.Turns)
		{
			auto part = Parts[turn.Name];
			int count = part && part->ListBitmap ? static_cast<int>(part->ListBitmap->size()) : 0;
			if (count < 2)
				continue;
			turn.At = Clamp(turn.At + (Board->Coil(turn.Coil) ? seconds : -seconds) * 4, 0.0f, 1.0f);
			int shown = static_cast<int>(turn.At * (count - 1) + 0.5f);
			if (shown != turn.Shown)
				part->SpriteSet(turn.Shown = shown);
		}
	}

	void RunStore(float seconds) // the gumball machine: each turn of its wheel lets one ball out
	{
		if (!W.StoreCoil)
			return;
		if (!Board->CoilNow(W.StoreCoil))
			return;
		if (StoreTurn <= 0)
			Play("store");
		StoreTurn += seconds;
		if (StoreTurn < 1.0f)
			return;
		StoreTurn = 0;
		Board->Pulse(W.StoreTurns, 0.1);
		if (Store.empty())
			return;
		bool white = Store.front();
		Store.pop_front();
		auto rail = FindRail(W.StoreOut);
		if (auto ball = NewBall(rail->Points[0], white))
			Ride(ball, rail, 300);
		Note(std::string("a ball from the store") + (white ? ", the white one" : ""));
	}

	// The clock. Which light beam is open at which time comes from the machine's own clock test
	void RunClock(float seconds)
	{
		if (!W.ClockForward)
			return;
		float way = (Board->CoilNow(W.ClockForward) ? 1.0f : 0) - (Board->CoilNow(W.ClockBack) ? 1.0f : 0);
		ClockAt += way * seconds * 720 / 30; // all round in 30 s (APPROXIMATION)
		ClockAt = std::fmod(ClockAt + 720, 720.0f);
		int hour = static_cast<int>(ClockAt / 60) % 12;
		float minute = std::fmod(ClockAt, 60.0f);
		static const int hours[12] = {0b0110, 0b1110, 0b1111, 0b1011, 0b0011, 0b0010, 0b1010, 0b1000, 0b1001, 0b1101, 0b1100, 0b0100};
		for (int k = 0; k < 4; k++)
			Board->Switch(95 + k, hours[hour] >> k & 1);
		static const struct { int Number; float Minute; } quarters[] = {{93, 0}, {92, 15}, {91, 30}, {94, 45}};
		for (auto& q : quarters)
		{
			float off = std::fabs(minute - q.Minute);
			Board->Switch(q.Number, std::min(off, 60 - off) < 3);
		}
	}

	void ShowClock()
	{
		auto part = Parts["Clock"];
		if (!W.ClockForward || !part)
			return;
		int count = static_cast<int>(part->ListBitmap ? part->ListBitmap->size() : 0);
		int shown = count ? static_cast<int>(ClockAt * count / 720 + 0.5f) % count : 0;
		if (shown != ClockShown && count)
			part->SpriteSet(ClockShown = shown);
	}

	void Flippers()
	{
		for (auto& flipper : W.Flippers)
		{
			bool up = Board->FlipperUp(flipper.first);
			auto& was = FlippersUp[flipper.first];
			if (up == was)
				continue;
			was = up;
			auto part = Parts[flipper.second];
			if (!part)
				continue;
			bool left = flipper.second.find("eft") != std::string::npos;
			Board->EndOfStroke(left, flipper.first.compare(0, 5, "upper") == 0 || flipper.first == "coil12" || flipper.first == "coil13" || flipper.first == "coil14", up);
			part->Message(up ? MessageCode::TFlipperExtend : MessageCode::TFlipperRetract, pb::time_now);
		}
	}

	void ShowLights(std::vector<std::pair<int, TLight*>>& lights, std::vector<int>& shown, bool lamps, bool force)
	{
		shown.resize(lights.size(), -1);
		for (size_t k = 0; k < lights.size(); k++)
		{
			int on = lamps ? Board->Lamp(lights[k].first) > 0.2f : Board->Coil(lights[k].first);
			if (on == shown[k] && !force)
				continue;
			shown[k] = on;
			lights[k].second->Message(on ? MessageCode::TLightResetAndTurnOn : MessageCode::TLightResetAndTurnOff, 0.0f);
		}
	}

	uint8_t DotsShown[128 * 32];

	void ShowDisplay()
	{
		auto part = Parts["Display"];
		if (!part || !part->ListBitmap || !part->RenderSprite)
			return;
		auto dots = Board->Dots();
		if (std::equal(dots, dots + 128 * 32, DotsShown))
			return;
		std::copy(dots, dots + 128 * 32, DotsShown);
		auto& place = part->RenderSprite->BmpRect;
		render::DisplayPlace = SDL_Rect{place.XPosition, place.YPosition, place.Width, place.Height};
		vpx_rules::PaintDots(part->ListBitmap->at(0).Bmp, dots);
		part->RenderSprite->DirtyFlag = true;
	}

	// ---- the game ----

	long long PlayerScore(int player)
	{
		long long score = 0;
		for (int k = 0; k < W.ScoreBytes; k++)
		{
			auto two = Board->Peek(static_cast<uint16_t>(W.RamScore + player * W.ScoreBytes + k));
			score = score * 100 + (two >> 4) * 10 + (two & 15);
		}
		return score;
	}

	void ReadGame()
	{
		if (!W.RamInGame)
			return;
		auto running = Board->Peek(W.RamInGame); // where that is the player's number itself, any
		Playing = running == 1 || (running && W.RamInGame == W.RamPlayer);
		int player = Clamp(static_cast<int>(Board->Peek(static_cast<uint16_t>(W.RamPlayer))), 1, 4);
		int ball = Board->Peek(static_cast<uint16_t>(W.RamBall));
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
				Note(text + std::string(", score ") + std::to_string(Table->CurScore));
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
			RunClock(step);
			seconds -= step;
		}
	}

	void PassTime(float seconds) // makes up time at once, in silence
	{
		Board->Quiet = true;
		RunBoard(seconds);
		Board->Quiet = false;
	}

	// ROM_SHOTS (development, with FT2_DEBUG=1): "seconds x y toX toY speed [level]; seconds sN; seconds f1; ..." : waits, then
	// fires a ball from a place at another, closes switch N for a moment (mFILE: writes the memory to a file), or works the flippers (f1, f2, f0)
	std::vector<std::string> Shots;
	size_t ShotNext;
	float ShotIn;

	void FireShots(float seconds)
	{
		if (ShotNext >= Shots.size() || (!Playing && W.RamInGame))
			return;
		float wait, x, y, toX, toY, speed;
		int number, level = 0;
		auto text = Shots[ShotNext].c_str();
		if (sscanf(text, "%f", &wait) != 1 || (ShotIn += seconds) < wait)
			return;
		char file[200];
		if (sscanf(text, "%f m%199s", &wait, file) == 2) // the machine's memory, to a file
		{
			std::ofstream out(file, std::ios::binary);
			for (int k = 0; k < 0x2000; k++)
				out.put(static_cast<char>(Board->Peek(static_cast<uint16_t>(k))));
		}
		else if (sscanf(text, "%f s%d", &wait, &number) == 2)
			Board->Pulse(number);
		else if (sscanf(text, "%f f%d", &wait, &number) == 2)
		{
			romtable::Input(number == 1 ? MessageCode::LeftFlipperInputPressed : MessageCode::LeftFlipperInputReleased);
			romtable::Input(number == 2 ? MessageCode::RightFlipperInputPressed : MessageCode::RightFlipperInputReleased);
		}
		else if (sscanf(text, "%f %f %f %f %f %f %d", &wait, &x, &y, &toX, &toY, &speed, &level) >= 6)
		{
			TBall* free = nullptr;
			for (auto ball : Table->BallList)
				if (ball->ActiveFlag && !ball->CollisionComp && !LooseBalls.count(ball))
					free = ball;
			if (!free)
				return;
			float len = std::hypot(toX - x, toY - y);
			Release(free, {x, y, 0}, (toX - x) / len, (toY - y) / len, speed, level);
			NotBefore[free] = 0;
		}
		Note(std::string("shot: ") + text);
		ShotNext++;
		ShotIn = 0;
	}

	std::string SaveName()
	{
		auto name = pb::DatFileName;
		return pb::make_path_name(name.substr(0, name.find_last_of('.')) + ".NV");
	}

	void SwitchOn()
	{
		Trough.clear();
		Store.clear();
		Outhole.clear();
		White.clear();
		for (auto& loose : LooseBalls) // new ones are put there
		{
			loose.first->HasGroupFlag = false;
			Forget(loose.first);
		}
		LooseBalls.clear();
		for (int k = 0; k < W.StoreStart; k++)
			Store.push_back(false);
		if (!Store.empty())
			Store[std::rand() % Store.size()] = true;
		for (int k = W.StoreStart; k < W.Balls; k++)
			Trough.push_back(false);
		TroughMoves = OutholeKick = ServeIn = StoreTurn = 0;
		Riders.clear();
		for (auto& hold : W.Holders)
			hold.second.Ball = nullptr;
		for (int number = 1; number <= Board->LastSwitch; number++)
			Board->Switch(number, false);
		for (auto number : W.Closed)
			Board->Switch(number, true);
		for (size_t k = 0; k < W.Trough.size(); k++)
			Board->Switch(W.Trough[k], Trough.size() > k);
		if (W.MetalBall)
			Board->Switch(W.MetalBall, !Trough.empty());
		Board->PowerOn();
		PassTime(Board->BootTime);
		for (int k = 1; k <= Board->LastCoil; k++)
			Board->TakeCoil(k);
		Board->RestartSound();
		for (auto& drop : W.Drops)
			SetDrop(drop, false);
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

bool romtable::Exists()
{
	return std::ifstream(FileName()).good();
}

bool romtable::Link(TPinballTable* table)
{
	Clear();
	if (!ReadWiring())
		return false;
	auto board = Machine::Make(W.Board);
	if (!board)
	{
		ftlog::Line("Machine: no such board: " + W.Board);
		return false;
	}
	std::vector<std::string> sound;
	for (auto& name : W.Sound)
		sound.push_back(pb::make_path_name(name));
	if (!board->Load(pb::make_path_name(W.Cpu), pb::make_path_name(W.Display), sound))
	{
		std::string names = W.Cpu + (W.Display.empty() ? "" : ", " + W.Display);
		for (auto& name : W.Sound)
			names += ", " + name;
		ftlog::Line("Machine: ROM files are missing next to the table (" + names + "); it runs without its rules");
		pb::ShowMessageBox(SDL_MESSAGEBOX_WARNING, W.Title.empty() ? "Table" : W.Title.c_str(),
		                   ("The machine's ROM files (" + names + ") are not next to the table.\nThe table's rules are in them.").c_str());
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
		if (!light) // L12, L12b: lamp 12; F17: flasher of coil 17
			continue;
		auto number = std::atoi(name.c_str() + 1);
		if (name[0] == 'F')
			Flashers.emplace_back(number, light);
		else if (name[0] == 'L' && number > 0 && number < 99)
			Lamps.emplace_back(number, light);
	}
	for (auto group : loader::sound_groups())
		if (auto name = loader::query_name(group))
			Sounds[name] = loader::get_sound_id(group);
	for (auto number : W.Optos)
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
	if (pb::DevDebug && getenv("ROM_SHOTS"))
	{
		std::istringstream all(getenv("ROM_SHOTS"));
		std::string shot;
		while (std::getline(all, shot, ';'))
			Shots.push_back(shot);
	}
	return true;
}

void romtable::Clear()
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
	Lamps.clear();
	Flashers.clear();
	LampShown.clear();
	FlasherShown.clear();
	Riders.clear();
	NotBefore.clear();
	Before.clear();
	White.clear();
	LooseBalls.clear();
	PartState.clear();
	Trough.clear();
	Store.clear();
	Outhole.clear();
	std::fill(std::begin(DotsShown), std::end(DotsShown), static_cast<uint8_t>(255));
	StartsLeft = 0;
	StartIn = LampIn = DisplayIn = MissingFor = 0;
	NudgeAge = 9;
	FlippersUp.clear();
	ShownBall = ShownPlayer = ClockShown = -1;
	ClockAt = 0;
	Playing = WasPlaying = false;
}

void romtable::Frame(float seconds)
{
	if (!Table || !Board)
		return;
	FireShots(seconds);
	WatchPlayfield();
	MoveRiders(seconds);
	Magnets(seconds);
	// further players only once the game runs: a program busy with its opening does not see the button (Godzilla)
	bool ready = StartsLeft == Table->PlayerCount || Playing || !W.RamInGame;
	if (StartsLeft > 0 && ready && (StartIn -= seconds) <= 0)
	{
		Board->Pulse(Board->StartSwitch, 0.1);
		StartsLeft--;
		StartIn = 1.5f;
	}
	RunBoard(seconds);
	NudgeAge += seconds;
	CoilsToParts();
	MoveParts(seconds);
	RunStore(seconds);
	Flippers();
	Balls(seconds);
	WatchLoose();
	PushOff();
	if ((LampIn -= seconds) <= 0)
	{
		LampIn = 0.03f;
		ShowLights(Lamps, LampShown, true, false);
		ShowClock();
		ReadGame();
	}
	ShowLights(Flashers, FlasherShown, false, false);
	if ((DisplayIn -= seconds) <= 0)
	{
		DisplayIn = 0.02f;
		ShowDisplay();
	}
	SendSound();
}

bool romtable::Input(MessageCode code)
{
	if (!Table || !Board)
		return false;
	int side;
	bool down;
	switch (code)
	{
	case MessageCode::PlungerInputPressed:
	case MessageCode::PlungerInputReleased:
		if (W.LaunchButton)
			Board->Switch(W.LaunchButton, code == MessageCode::PlungerInputPressed);
		return false; // the engine's plunger works all the same
	case MessageCode::LeftFlipperInputPressed: side = 1; down = true; break;
	case MessageCode::LeftFlipperInputReleased: side = 1; down = false; break;
	case MessageCode::RightFlipperInputPressed: side = 0; down = true; break;
	case MessageCode::RightFlipperInputReleased: side = 0; down = false; break;
	default: return false;
	}
	// the program works the coils
	Board->FlipperButton(side == 1, down);
	return true;
}

void romtable::Nudged()
{
	if (!Table || !Board)
		return;
	// the plumb bob: it touches when a push follows the last one closely (APPROXIMATION). The program counts the warnings
	if (NudgeAge < 0.6f)
	{
		Board->Pulse(Board->TiltSwitch, 0.05);
		Note("tilt bob");
	}
	NudgeAge = 0;
}

float romtable::Loudness(int soundIndex, TPinballComponent* source) // Vol
{
	auto ball = dynamic_cast<TBall*>(source);
	if (!ball || ball->CollisionComp)
		return 1.0f;
	for (auto name : {"snd_rubber", "snd_metal", "snd_gate"})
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

bool romtable::Handle(MessageCode code, TPinballComponent* cmp)
{
	if (!Table || !Board)
		return false;
	if (!cmp || !cmp->GroupName || code != MessageCode::ControlCollision)
		return true;
	std::string name = cmp->GroupName;
	if (name == "Drain")
	{
		for (auto& loose : LooseBalls)
			if (!loose.first->ActiveFlag)
				return true; // not one of those in play: WatchLoose puts it back
		bool white = false; // the engine does not say which ball: the one lowest on the table that is no longer there
		for (auto ball : Table->BallList)
			if (!ball->ActiveFlag && White.erase(ball))
				white = true;
		Outhole.push_back(white);
		Note("drained");
		return true;
	}
	for (auto& drop : W.Drops)
		if (drop.Name == name)
		{
			if (!drop.Fallen)
				SetDrop(drop, true);
			return true;
		}
	for (auto& captive : W.Captives)
		if (captive.Name == name)
		{
			float fastest = 0; // of the ball that hit it: the nearest one
			for (auto ball : Table->BallList)
				if (ball->ActiveFlag && !ball->CollisionComp)
					fastest = std::max(fastest, ball->Speed / Scale);
			Board->Pulse(captive.Near, 0.06);
			if (fastest > captive.Hard)
				Board->Pulse(captive.Far, 0.06);
			return true;
		}
	auto touch = W.Touches.find(name);
	if (touch != W.Touches.end())
		Board->Pulse(touch->second);
	return true;
}

bool romtable::TableHandler(MessageCode code)
{
	if (!Table || !Board)
		return false;
	switch (code)
	{
	case MessageCode::NewGame:
	{
		if (Playing || static_cast<int>(Trough.size()) < W.Balls - W.StoreStart) // the engine has taken the balls off the table
			SwitchOn();
		Table->PlayerCount = std::min(Table->PlayerCount, 4);
		Board->Quiet = true; // free play: the coins fall in silence
		for (int coin = 0; coin < Table->PlayerCount * Board->CoinsAPlayer + 2; coin++)
			Board->Coin();
		Board->Quiet = false;
		Board->RestartSound();
		StartsLeft = Table->PlayerCount;
		StartIn = 0.5f;
		ShownBall = ShownPlayer = -1;
		Note("new game, players " + std::to_string(Table->PlayerCount));
		break;
	}
	case MessageCode::StartGamePlayer1:
		ShowLights(Lamps, LampShown, true, true); // the engine has just put every light out
		ShowLights(Flashers, FlasherShown, false, true);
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
