// Captain Hero rules, translated from hero.exe hero\src\control.cpp (see ft2_hero.h).
//
// Conventions as in ft1_pirates.cpp: each function carries its original address (0x4020d8), data globals keep
// their address in their name (g_441230), the per-player block at 0x449924 is PlayerState (its offsets in the
// member names), message codes are written in Full Tilt 2 numbers through Msg() (ft2/ft1_engine.md), TODO
// markers name what is not translated yet.

#include "pch.h"
#include <algorithm>
#include <unordered_map>
#include "ft2_hero.h"

#include "control.h"
#include "midi.h"
#include "render.h"
#include "TFlagSpinner.h"
#include "TRamp.h"
#include "TTextBox.h"
#include "translations.h"
#include "ft_log.h"
#include "ft2_boxes.h"
#include "ft2_animation.h"
#include "ft2_control.h"
#include "ft2_floaters.h"
#include "pb.h"
#include "score.h"
#include "table_art.h"
#include "timer.h"
#include "TBall.h"
#include "TCollisionComponent.h"
#include "TLight.h"
#include "TBumper.h"
#include "TPinballComponent.h"
#include "TPinballTable.h"
#include "TSink.h"
#include "TSound.h"
#include "TTextBox.h"
#include "translations.h"

namespace
{
	bool Active = false;

	std::vector<component_tag_base*>& TagRegistry()
	{
		static std::vector<component_tag_base*> registry;
		return registry;
	}

	struct TagReg
	{
		explicit TagReg(component_tag_base* tag) { TagRegistry().push_back(tag); }
	};

	// ---- the parts (the tag list at 0x440bf0 and the rule table at 0x4403a0) ----
#define H_TAG(type, name) component_tag<type> name{#name}; TagReg reg_##name{&name};
#include "ft2_hero_parts.inc"
#undef H_TAG

	TPinballTable* Table() { return control::TableG; } // 0x43d074

	// ---- engine calls ----
	// A part's Message in Full Tilt 2 numbers: lights 0-29 as this engine (27 / 28 / 29: show on / show off /
	// back to the real state, FT1's temporary override), 1000 and up the same, the rest FT1 + 2
	MessageCode Ft2Code(int code)
	{
		switch (code)
		{
		case 27: return MessageCode::TLightFtTmpOverrideOn;
		case 28: return MessageCode::TLightFtTmpOverrideOff;
		case 29: return MessageCode::TLightFtResetOverride;
		case 55: return MessageCode::TPopupTargetDisable;  // FT1 53
		case 56: return MessageCode::TPopupTargetEnable;   // FT1 54
		case 64: return MessageCode::TGateDisable;         // FT1 62 (0x4248a8: open)
		case 65: return MessageCode::TGateEnable;          // FT1 63 (close)
		case 66: return MessageCode::TKickoutRestartTimer; // FT1 64
		case 67: return MessageCode::TSinkResetTimer;      // FT1 65 (eject)
		case 77: return MessageCode::Ft1Activate;          // FT1 75
		case 78: return MessageCode::Ft1Deactivate;        // FT1 76
		case 1016: return MessageCode::PlungerFeedBall;
		case 1017: return MessageCode::PlungerStartFeedTimer;
		case 1018: return MessageCode::PlungerLaunchBall;
		case 1019: return MessageCode::PlungerRelaunchBall;
		case 1023: return MessageCode::SwitchToNextPlayer;
		case 1022: return MessageCode::PlayerChanged; // the table's player switch sends 1022 (mad.exe 0x42192e)
		case 1024: return MessageCode::GameOver;
		case 1026: return MessageCode::Reset;
		default:
			if (code < 30 || code >= 1000)
				return static_cast<MessageCode>(code);
			ftlog::Line("Captain Hero rules: FT2 message " + std::to_string(code) + " not mapped yet");
			return static_cast<MessageCode>(code);
		}
	}

	int Msg(TPinballComponent* comp, int code, float value)
	{
		if (!comp)
			return 0;
		// a bumper's 12 / 13 show and hide it (FT2's bumper class, mad.exe 0x41b194); 11 stays its picture
		if ((code == 12 || code == 13) && dynamic_cast<TBumper*>(comp))
			return comp->Message(code == 12 ? MessageCode::Ft2BumperShow : MessageCode::Ft2BumperHide, value);
		return comp->Message(Ft2Code(code), value);
	}

	int Msg(component_tag_base& tag, int code, float value)
	{
		return Msg(tag.GetComponent(), code, value);
	}

	void Play(component_tag<TSound>& sound) // the sound's virtual +0x18
	{
		if (sound.Component)
			sound.Component->Play(nullptr, "ft2_hero");
	}

	void Activate(component_tag_base& tag, bool on) // a part's +4 (ActiveFlag)
	{
		if (auto comp = tag.GetComponent())
			comp->ActiveFlag = on;
	}

	std::string Text(int id) // 0x415428: LoadString from the table's program
	{
		return table_art::Text(id, "");
	}

	std::string Format(int textId, long value) // 0x415428 + 0x437d14 (sprintf)
	{
		char buffer[256];
		snprintf(buffer, sizeof buffer, Text(textId).c_str(), value);
		return buffer;
	}

	int Rand() { return rand() & 0x7fff; } // 0x439984

	void KillTimer(int& timer) // 0x431844 and clearing the variable, as the rules always do
	{
		if (timer)
			timer::kill(timer);
		timer = 0;
	}

	// 0x4011a0: take a floater down
	void FloaterRelease(int& floater)
	{
		ft2_floaters::Release(floater);
	}

	// 0x40a290 / 0x40a2dc / 0x40a328 EmitText with style 0 / 1 / 2, and the same by text id (0x40a2b0 / 0x40a2fc /
	// 0x40a348)
	int Emit(int style, TPinballComponent* comp, const std::string& text, float seconds, int dx = 0, int dy = 0)
	{
		return ft2_floaters::EmitText(style, comp, text.c_str(), dx, dy, seconds);
	}

	int EmitId(int style, TPinballComponent* comp, int textId, float seconds, int dx = 0, int dy = 0)
	{
		return ft2_floaters::EmitTextId(style, comp, textId, dx, dy, seconds);
	}

	const float Forever = 1.0e9f; // 0x4e6e6b28

	// 0x409d9c / 0x409ebc: a text in one of the table's boxes
	void Box(int index, const std::string& text, float seconds)
	{
		ft2_boxes::Show(index, text.empty() ? nullptr : text.c_str(), seconds);
	}

	void BoxClear(int index)
	{
		ft2_boxes::Show(index, nullptr, 0.0f);
	}

	TBall* CollisionBall() { return ft2_control::CollidingBall; } // 0x445f10: the ball of the collision

	// 0x40ede8: the ball leaves play (+4 off, +0x69 |= 1, sprite hidden)
	void BallDisable(TBall* ball)
	{
		if (ball)
			ball->Disable();
	}

	// ---- the table's score (pbctrl.cpp 0x42a100) ----
	int Multiplier = 1;            // table +0x12d: the score multiplier itself (1-5; this engine keeps an index)
	int SuperJackpot = 0;          // table +0x149
	bool SuperJackpotFlag = false; // table +0x14d

	int AddScore(int points)
	{
		auto t = Table();
		if (t->JackpotScoreFlag) // +0x145 / +0x141
			t->JackpotScore = std::min(t->JackpotScore + points, 10000000);
		if (SuperJackpotFlag)
			SuperJackpot = std::min(SuperJackpot + points, 20000000);
		if (t->BonusScoreFlag) // +0x13d / +0x139
			t->BonusScore = std::min(t->BonusScore + points, 5000000);
		auto added = points * Multiplier + t->ScoreAdded; // +0x12d, +0x131
		t->CurScore += added;
		if (t->CurScore > 1000000000)
		{
			t->CurScore -= 1000000000;
			t->CurScoreE9++;
		}
		score::set(t->CurScoreStruct, t->CurScore);
		// the score into box 2 (text 2040 "%ld") and the jackpot into box 3 (text 2041)
		Box(2, Format(2040, t->CurScore), Forever);
		Box(3, Format(2041, t->JackpotScore), Forever);
		return added;
	}

	// ---- light sequences (0x408f30 sets them up: lights, count, index, step, timer; +0x14 the mode) ----
	struct LightSeq
	{
		std::vector<component_tag<TLight>*> Lights;
		float Step = 0.0f;
		int Index = 0;
		int Timer = 0; // +0x10
		int Mode = 0;  // +0x14

		int Count() const { return static_cast<int>(Lights.size()); }
	};

	void LightSet(component_tag<TLight>* light, bool on) // Message 17 (on / off by value)
	{
		Msg(*light, 17, on ? 1.0f : 0.0f);
	}

	// 0x4011c0: all off, the first on, from the start
	void SeqFirst(LightSeq& seq)
	{
		for (auto light : seq.Lights)
			LightSet(light, false);
		seq.Index = 0;
		LightSet(seq.Lights[0], true);
		KillTimer(seq.Timer);
	}

	// 0x40121c: all off
	void SeqOff(LightSeq& seq)
	{
		for (auto light : seq.Lights)
			LightSet(light, false);
		seq.Index = -1;
		KillTimer(seq.Timer);
	}

	// 0x401260: only light `index` on
	void SeqShow(LightSeq& seq, int index)
	{
		seq.Index = index;
		for (int i = 0; i < seq.Count(); i++)
			LightSet(seq.Lights[i], i == seq.Index);
	}

	// 0x4012b0
	void SeqStop(LightSeq& seq)
	{
		KillTimer(seq.Timer);
	}

	// 0x4012fc - mode 0: on to the end and round to the first, then stop
	bool SeqStepRound(LightSeq& seq)
	{
		if (seq.Index == -1)
			seq.Index = 0;
		if (seq.Count() - 1 == seq.Index)
		{
			LightSet(seq.Lights[seq.Index], false);
			seq.Index = 0;
			LightSet(seq.Lights[0], true);
			return false;
		}
		LightSet(seq.Lights[seq.Index], false);
		seq.Index++;
		LightSet(seq.Lights[seq.Index], true);
		return true;
	}

	// 0x401390 - mode 1: on to the last and stay there
	bool SeqStepToEnd(LightSeq& seq)
	{
		if (seq.Index == -1)
			seq.Index = 0;
		if (seq.Count() - 1 == seq.Index)
			return false;
		LightSet(seq.Lights[seq.Index], false);
		seq.Index++;
		LightSet(seq.Lights[seq.Index], true);
		return true;
	}

	// 0x4013f0 - mode 2: back to the first, then all off
	bool SeqStepBack(LightSeq& seq)
	{
		if (seq.Index <= 0)
		{
			LightSet(seq.Lights[0], false);
			seq.Index = -1;
			return false;
		}
		LightSet(seq.Lights[seq.Index], false);
		seq.Index--;
		LightSet(seq.Lights[seq.Index], true);
		return true;
	}

	// 0x40145c: one step, and the next after the sequence's step time while it goes on
	void SeqTick(int, void* arg)
	{
		auto& seq = *static_cast<LightSeq*>(arg);
		bool more;
		if (seq.Mode == 0)
			more = SeqStepRound(seq);
		else if (seq.Mode == 1)
			more = SeqStepToEnd(seq);
		else if (seq.Mode == 2)
			more = SeqStepBack(seq);
		else
			more = false;
		if (more)
		{
			if (seq.Timer)
				timer::kill(seq.Timer);
			seq.Timer = timer::set(seq.Step, &seq, SeqTick);
		}
		else
			KillTimer(seq.Timer);
	}

	// 0x4012cc: run in `mode`
	void SeqRun(LightSeq& seq, int mode)
	{
		seq.Mode = mode;
		KillTimer(seq.Timer);
		SeqTick(0, &seq);
	}

	LightSeq MakeSeq(std::initializer_list<component_tag<TLight>*> lights, float step)
	{
		LightSeq seq;
		seq.Lights = lights;
		seq.Step = step;
		return seq;
	}

	// The sequences (address of each block; lists from 0x408f30 and the data segment)
	LightSeq Seq441510 = MakeSeq({&lighthouse_spotlight_a, &lighthouse_spotlight_b, &lighthouse_spotlight_c,
	                              &lighthouse_spotlight_d, &lighthouse_spotlight_e, &lighthouse_spotlight_f,
	                              &lighthouse_spotlight_g, &lighthouse_spotlight_h}, 0.25f);
	LightSeq Seq441698 = MakeSeq({&hero01a, &hero01b, &hero01c, &hero01d, &hero01e, &hero01f, &hero01g, &hero01h,
	                              &hero01i, &hero01j, &hero01k, &hero01l, &hero01m, &hero01n, &hero01o}, 0.15f);
	LightSeq Seq4416b0 = MakeSeq({&top02a, &top02b, &top02c, &top02d, &top02e, &top02f, &top02g, &top02h, &top02i},
	                             0.15f);
	LightSeq Seq4416c8 = MakeSeq({&top03a, &top03b, &top03c, &top03d, &top03e, &top03f, &top03g, &top03h, &top03i},
	                             0.15f);
	LightSeq Seq44172c = MakeSeq({&hero02z}, 0.05f);
	LightSeq Seq441744 = MakeSeq({&hero02a, &hero02b, &hero02c, &hero02d, &hero02e, &hero02f, &hero02g, &hero02f,
	                              &hero02e, &hero02d, &hero02c, &hero02b}, 0.05f);
	LightSeq Seq44175c = MakeSeq({&hero02m, &hero02l, &hero02k, &hero02j, &hero02i, &hero02h}, 0.1f);
	LightSeq Seq441864 = MakeSeq({&hero03Aa, &hero03Ab, &hero03Ac, &hero03Ad, &hero03Ae, &hero03Af, &hero03Ag,
	                              &hero03Ah, &hero03Ag, &hero03Af, &hero03Ae, &hero03Ad, &hero03Ac, &hero03Ab,
	                              &hero03Aa}, 0.05f);
	LightSeq Seq44187c = MakeSeq({&hero03Ba, &hero03Bb, &hero03Bc, &hero03Bd, &hero03Be, &hero03Bf, &hero03Bg,
	                              &hero03Bh, &hero03Bg, &hero03Bf, &hero03Be, &hero03Bd, &hero03Bc, &hero03Bb,
	                              &hero03Ba}, 0.05f);
	LightSeq Seq441894 = MakeSeq({&hero03Ca, &hero03Cb, &hero03Cc, &hero03Cd, &hero03Ce, &hero03Cf, &hero03Cg,
	                              &hero03Ch, &hero03Cg, &hero03Cf, &hero03Ce, &hero03Cd, &hero03Cc, &hero03Cb,
	                              &hero03Ca}, 0.05f);
	LightSeq Seq4418ac = MakeSeq({&hero03Da, &hero03Db, &hero03Dc, &hero03Dd, &hero03De, &hero03Df, &hero03Dg,
	                              &hero03Dh, &hero03Dg, &hero03Df, &hero03De, &hero03Dd, &hero03Dc, &hero03Db,
	                              &hero03Da}, 0.05f);
	LightSeq Seq441930 = MakeSeq({&hero04a, &hero04b, &hero04c, &hero04d, &hero04e, &hero04f, &hero04g, &hero04h,
	                              &hero04i, &hero04j}, 0.1f);
	LightSeq Seq441948 = MakeSeq({&hero04a, &hero04Ba, &hero04Bb, &hero04Bc, &hero04Bd, &hero04Be, &hero04Bd,
	                              &hero04Bc, &hero04Bb, &hero04Ba}, 0.05f);
	LightSeq Seq441960 = MakeSeq({&hero04z}, 0.05f);
	LightSeq Seq441978 = MakeSeq({&hero04Be, &hero04Bd, &hero04Bc, &hero04Bb, &hero04Ba, &hero04a}, 0.05f);
	LightSeq Seq4419ac = MakeSeq({&hero05a, &hero05b, &hero05c, &hero05d, &hero05e, &hero05f, &hero05g}, 0.05f);
	LightSeq Seq4419c8 = MakeSeq({&hero06a}, 0.05f);
	LightSeq Seq441a10 = MakeSeq({&lslng1of, &lslng1on, &lslng2of, &lslng2on, &lslng3of, &lslng3on}, 0.3f);
	LightSeq Seq441a28 = MakeSeq({&rslng1of, &rslng1on, &rslng2of, &rslng2on, &rslng3of, &rslng3on}, 0.3f);
	LightSeq Buildings[10] = {
		MakeSeq({&building01a, &building01b, &building01c}, 0.0f), // 0x441ac0
		MakeSeq({&building02a, &building02b, &building02c}, 0.0f),
		MakeSeq({&building03a, &building03b, &building03c}, 0.0f),
		MakeSeq({&building04a, &building04b, &building04c}, 0.0f),
		MakeSeq({&building05a, &building05b, &building05c}, 0.0f),
		MakeSeq({&building06a, &building06b, &building06c}, 0.0f),
		MakeSeq({&building07a, &building07b, &building07c}, 0.0f),
		MakeSeq({&building08a, &building08b, &building08c}, 0.0f),
		MakeSeq({&building09a, &building09b, &building09c}, 0.0f),
		MakeSeq({&building10a, &building10b, &building10c}, 0.0f), // 0x441b98
	};
	LightSeq* Seq4412a4[4] = {&Seq441864, &Seq44187c, &Seq441894, &Seq4418ac}; // a henchman's lights

	// ---- the per-player block (0x449924, 0xc0 bytes; saved per player at 0x4499e4) ----
	struct PlayerState
	{
		int Diverter;           // +0x00: plunger diverters (0x4015c8)
		int Building[10];       // +0x04: each building's picture (0x401630)
		int Beaten[5];          // +0x2c (0x449950): Quake, Mad Scientist, Mystman, Slime Man, Mr. Pling beaten
		int s40;                // +0x40
		int s44;                // +0x44
		int BumpHits;           // +0x48 (0x44996c): pop hits in mode 4
		int HenchmanHits;       // +0x4c (0x449970)
		int PlingHits;          // +0x50 (0x449974): Mr. Pling's hits in mode 5
		int Drop29Hit[18];      // +0x54 (0x449978): a_drop29..46 hit
		int QuakeHit[9];        // +0x9c (0x4499c0): the Quake targets hit, kept for the next Quake
	};
	static_assert(sizeof(PlayerState) == 0xc0, "the original block is 0xc0 bytes");
	PlayerState St{};            // 0x449924
	PlayerState Saved[4]{};      // 0x4499e4

	int g_43d07c = 0; // the skill shot's extra ball given this game? (cleared with the block)
	int g_43d080 = 0; // the skill shot's extra ball given (once per game)
	int g_43d084 = 0;
	int g_43d088 = 0; // the mode (battle) running, 0 none
	TPinballComponent* g_43d078 = nullptr; // the part that scored last

	void RuleCall(int code, TPinballComponent* comp);
	int PopMultiplier(); // 0x405de8

	// 0x401a38 - score a hit: the pops count times the pop multiplier; a floating score over the part
	int ScoreHit(TPinballComponent* comp, int points)
	{
		if (comp != g_43d078)
		{
			if (g_43d078)
				RuleCall(79, g_43d078); // FT2 79 (FT1 77): the last hit moved on
			g_43d078 = comp;
		}
		if (comp && comp->GroupName &&
			(!strcmp(comp->GroupName, "a_bump01") || !strcmp(comp->GroupName, "a_bump02") ||
			 !strcmp(comp->GroupName, "a_bump03")))
			points *= PopMultiplier();
		if (comp)
			ft2_floaters::EmitScore(comp, points * Multiplier); // 0x40a374
		return AddScore(points);
	}

	// 0x401aec: a light lit (on, timed on or flashing)
	bool LightLit(component_tag<TLight>& light)
	{
		return light.Component && light.Component->light_on();
	}

	// 0x401b14: a light flashing
	bool LightFlashing(component_tag<TLight>& light)
	{
		return light.Component && light.Component->FlasherOnFlag;
	}

	// 0x401b24: lit and not flashing
	bool LightSteady(component_tag<TLight>& light)
	{
		return LightLit(light) && !LightFlashing(light);
	}


	// 0x401b90 - the ramps and s_elev01: no rule
	void Rule_401b90(MessageCode, TPinballComponent*)
	{
	}

	// ---- light_92 (0x401b98 - 0x401ca8): on for a while, then flashing 5 s, then off ----
	int g_441230 = 0; // 0 off, 1 on, 2 flashing
	int g_44122c = 0; // its timer

	void Light92Timer(int, void*) // 0x401b98
	{
		if (g_441230 == 1)
		{
			g_441230 = 2;
			Msg(light_92, 17, 0.0f);
			Msg(light_92, 4, 0.0f); // flash
			g_44122c = timer::set(5.0f, nullptr, Light92Timer);
		}
		else if (g_441230 == 2)
		{
			g_441230 = 0;
			Msg(light_92, 28, 0.0f);
		}
	}

	void Light92Off() // 0x401c14
	{
		Msg(light_92, 28, 0.0f);
		KillTimer(g_44122c);
		g_441230 = 0;
	}

	void Light92On(short seconds) // 0x401c4c
	{
		if (g_441230 == 1 || g_441230 == 2)
			return;
		Light92Off();
		g_441230 = 1;
		Msg(light_92, 17, 1.0f);
		g_44122c = timer::set(static_cast<float>(seconds), nullptr, Light92Timer);
	}

	bool Light92Up() // 0x401ca8
	{
		return g_441230 != 0;
	}

	// ---- the skill shot (0x401cbc, 0x401da0) ----
	int g_441234 = 0; // the chase timer
	int g_441238 = 0; // its step
	component_tag<TLight>* g_44123c[4] = {&light_a5, &light_a6, &light_a7, &light_a8};

	void SkillLane(int lane); // 0x4040f8
	void SkillReturn();       // 0x4041fc
	void Rule_40764c(int* value, int add, int times, int max); // 0x40764c
	void Rule_40758c();    // 0x40758c: the jackpot box
	void LeftForcefieldOn();  // 0x404cf0
	void RightForcefieldOn(); // 0x404d5c

	// 0x401cbc: the lights chase round light_a5..a8; after 22 steps the ball comes back (0x4041fc)
	void SkillChase(int, void*)
	{
		KillTimer(g_441234);
		if (g_441238 > 0x15)
		{
			g_441238 = 0;
			SkillLane(2);
			Msg(light_a8, 17, 1.0f);
			Msg(light_a7, 17, 1.0f);
			Table()->MultiballCount++; // +0x161
			SkillReturn();
			return;
		}
		LightSet(g_44123c[g_441238 % 4], false);
		g_441238++;
		LightSet(g_44123c[g_441238 % 4], true);
		g_441234 = timer::set(0.1f, nullptr, SkillChase);
	}

	// 0x401da0 - ss_trigger: a ball slower than 80 is the skill shot; a roll of 1-10 picks the award, the ball goes
	// into the skill shot and comes back after the chase
	void Rule_401da0(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76) // FT2 collision
		{
			auto ball = CollisionBall();
			if (!ball || ball->Speed >= 80.0f) // the constant at 0x401fd0
				return;
			auto roll = Rand() % 10 + 1;
			if (roll <= 5)
			{
				EmitId(1, light_a7.GetComponent(), 3051, 3.0f); // 500,000! JACKPOT INCREASE!
				ScoreHit(nullptr, 500000);
				Rule_40764c(&Table()->JackpotScore, 500000, 1, 5000000); // table +0x141
				Rule_40758c();
			}
			else if (roll <= 7)
			{
				EmitId(1, light_a7.GetComponent(), 3052, 3.0f); // 500,000! FORCEFIELDS!
				ScoreHit(nullptr, 500000);
				LeftForcefieldOn();
				RightForcefieldOn();
			}
			else if (roll <= 9)
			{
				EmitId(1, light_a7.GetComponent(), 3053, 3.0f); // 1,000,000!
				ScoreHit(nullptr, 1000000);
			}
			else
			{
				ScoreHit(nullptr, 500000);
				if (g_43d080)
				{
					EmitId(1, light_a7.GetComponent(), 3052, 3.0f); // 500,000! FORCEFIELDS!
					LeftForcefieldOn();
					RightForcefieldOn();
				}
				else
				{
					EmitId(1, light_a7.GetComponent(), 3054, 3.0f); // 500,000! EXTRA BALL!
					Table()->ExtraBalls++; // +0x15d
					g_43d080 = 1;
				}
			}
			BallDisable(ball);
			Table()->MultiballCount--;
			Play(wave01);
			Msg(light_a8, 17, 0.0f);
			Msg(light_a5, 17, 0.0f);
			Msg(light_a6, 17, 0.0f);
			Msg(light_a7, 17, 0.0f);
			g_441234 = timer::set(0.1f, nullptr, SkillChase);
		}
		else if (c == 1017) // new ball
		{
			KillTimer(g_441234);
			g_441238 = 0;
		}
	}

	// ---- the plunger (0x401fd4 - 0x4020d8) ----
	int g_441254 = 0; // wave56 repeat timer
	int g_441258 = 0;
	int g_44124c = 0; // diverter timer
	int g_441250 = 0;
	int g_44125c = 0; // the "Player n" floater

	void PullSound(int, void*) // 0x401fd4: wave56 every 0.5 s while the plunger is held
	{
		KillTimer(g_441254);
		Play(wave56);
		g_441254 = timer::set(0.5f, nullptr, PullSound);
	}

	void Timer402010(int, void*) // 0x402010
	{
		KillTimer(g_441254);
		KillTimer(g_441258);
		Play(wave52);
	}

	// 0x4015c8: the plunger diverters for the block's state (0: launch closed (65), return open (64); 1 the other
	// way round)
	void Diverters(PlayerState& state)
	{
		Msg(plunger_diverter_launch, state.Diverter == 0 ? 65 : 64, 0.0f);
		Msg(plunger_diverter_return, state.Diverter == 0 ? 64 : 65, 0.0f);
	}

	void DiverterTimer(int, void*) // 0x402044
	{
		KillTimer(g_44124c);
		St.Diverter = 1;
		Diverters(St);
		KillTimer(g_441254);
	}

	void DiverterLaunch() // 0x402088
	{
		KillTimer(g_44124c);
		St.Diverter = 0;
		Diverters(St);
	}

	void DiverterLaunchThenReturn() // 0x4020b8
	{
		DiverterLaunch();
		g_44124c = timer::set(1.0f, nullptr, DiverterTimer);
	}

	void TableRules(int code); // 0x407320

	// 0x4020d8 - plunger
	void Rule_4020d8(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		switch (c)
		{
		case 1017: // new ball
		{
			TableRules(c);
			FloaterRelease(g_44125c);
			Msg(light_59, 17, 0.0f);
			g_43d078 = nullptr;
			g_43d084 = 0;
			Light92Off();
			Box(5, Text(3000), Forever); // Launch Ball
			BoxClear(8);
			g_44125c = Emit(1, light_98.GetComponent(), Format(3067, Table()->CurrentPlayer + 1), 3.0f); // Player %ld
			Play(wave17);
			break;
		}
		case 1004: // pulled
			KillTimer(g_441254);
			g_441254 = timer::set(0.1f, nullptr, PullSound);
			break;
		case 1005: // released
			DiverterLaunchThenReturn();
			KillTimer(g_441254);
			Play(wave52);
			if (!g_43d07c)
			{
				g_43d07c = 1;
				Light92On(10);
				BoxClear(5);
			}
			break;
		case 1019: // relaunch
			DiverterLaunchThenReturn();
			g_441250 = 0;
			Play(wave56);
			KillTimer(g_441258);
			g_441258 = timer::set(0.4f, nullptr, Timer402010);
			break;
		case 76: // collision
			if (!g_44124c)
				DiverterLaunch();
			g_441250 = 0;
			break;
		default:
			break;
		}
	}

	// ---- pop bumpers (0x4022bc - 0x4023c8) ----
	int g_441260 = 1000; // their value
	int g_441264 = 0;    // hits towards the next step
	int g_441268 = 0;    // the repair text's timer
	int g_44126c = 0;    // repairs wanted (damage on the city)
	int g_441270 = 0;    // the "Hit Bumpers to Repair Buildings" floater
	int g_441274 = 0;    // the Slime Man floater

	void PopRaise() // 0x4022bc: 1,000 more, up to 5,000
	{
		if (g_441260 < 5000)
			g_441260 += 1000;
		g_441264 = 0;
	}

	void PopMax() // 0x4022e0
	{
		g_441260 = 5000;
		g_441264 = 0;
	}

	// 0x4022f8: a pop's value with `hits` counted, raising it by `step` every `every` hits up to `max`;
	// *raised when it went up. Super Strength (0x405de8 = 3) counts a hit three times.
	int PopValue(int* value, int* hits, int step, int every, int max, int* raised)
	{
		auto before = *value;
		auto strength = PopMultiplier();
		*raised = 0;
		for (int i = 0; i < strength; i++)
			if (++*hits >= every)
			{
				*value += step;
				*raised = 1;
				if (*value > max)
					*value = max;
				*hits = 0;
			}
		return before;
	}

	void RepairText(int, void*) // 0x402374: after a pause, the repair text over a_bump03 again
	{
		if (!g_441268)
			return;
		KillTimer(g_441268);
		if (g_44126c)
		{
			FloaterRelease(g_441270);
			g_441270 = EmitId(1, a_bump03.GetComponent(), 3001, Forever); // Hit Bumpers to \n Repair Buildings
		}
	}

	void Repair(int buildings); // 0x408940
	void ModeHit();             // 0x407678
	void EndBattle(int success); // 0x407e08

	// 0x4023c8 - a_bump01..03: the pop value; they repair the city; mode 4: 8 hits on a_bump01 win it
	void Rule_4023c8(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			int raised;
			auto points = PopValue(&g_441260, &g_441264, 1000, 8, 5000, &raised);
			ScoreHit(caller, points);
			if (raised)
				Play(wave18);
			else
				Play(wave02);
			if (raised || PopMultiplier() > 1)
				Repair(points / 1000);
			ModeHit();
			if (g_441268)
				KillTimer(g_441268);
			else
				FloaterRelease(g_441270);
			if (g_44126c)
				g_441268 = timer::set(0.5f, nullptr, RepairText);
			if (g_43d088 == 4 && caller && caller->GroupName && !strcmp(caller->GroupName, "a_bump01"))
			{
				SeqRun(Seq441948, 0);
				SeqOff(Seq441930);
				if (++St.BumpHits >= 8)
				{
					EndBattle(1);
					return;
				}
				if (St.BumpHits == 1)
					Play(wave67);
				else if (St.BumpHits == 2)
					Play(wave91);
				else if (St.BumpHits == 3)
					Play(wave68);
				auto text = Format(3074, 8 - St.BumpHits); // Slime Man\n````%ld
				FloaterRelease(g_441274);
				g_441274 = Emit(1, a_bump01.GetComponent(), text, Forever);
			}
		}
		else if (c == 1017)
		{
			g_441260 = 1000;
			g_441264 = 0;
			if (g_441268)
				KillTimer(g_441268);
			else if (g_44126c)
			{
				FloaterRelease(g_441270);
				g_441270 = EmitId(1, a_bump03.GetComponent(), 3001, Forever);
			}
		}
	}

	// ---- the henchmen a_bump04..07 (0x402614 - 0x4029bc) ----
	int g_44127c = -1; // the henchman up (0-3), -1 none
	int g_441278 = 0;  // his floater
	int g_441280 = 0;  // the henchman timer
	int g_4464e8 = 0;  // the engine's tag for the next ball a sink puts out (sinks copy it into the ball +0x140)
	component_tag_base* g_441284[4] = {&a_bump04, &a_bump05, &a_bump07, &a_bump06};
	component_tag_base* g_441294[4] = {&s_sink24, &s_sink22, &s_sink23, &s_sink21};

	void HenchmanNext(int, void*); // 0x4028c4

	void HenchmanThrow(int, void*) // 0x402614: the henchman throws a ball at Captain Hero (his sink puts one out)
	{
		g_4464e8 = 3;
		TSink::Ft2NextEjectTag = 3;
		Msg(*g_441294[g_44127c], 67, -1.0f);
		Table()->MultiballCount++;
		KillTimer(g_441280);
		HenchmanNext(0, nullptr);
	}

	void HenchmanHide(int index) // 0x402774
	{
		if (index == -1)
			return;
		Msg(*g_441284[index], 13, 0.0f); // the henchman gone (FT2 13: the bumper hidden, mad.exe 0x41b322)
		Activate(*g_441294[index], false);
		SeqOff(*Seq4412a4[index]);
	}

	void HenchmanShow(int index) // 0x4027b8
	{
		Msg(*g_441284[index], 12, 0.0f);
		Activate(*g_441294[index], true);
		SeqFirst(*Seq4412a4[index]);
		g_44127c = index;
	}

	bool HenchmanFree(TPinballComponent* bumper); // 0x408dec

	void HenchmanMove() // 0x402818: the next henchman along, if nothing is in his way
	{
		int next = g_44127c == -1 ? 0 : (g_44127c + 1) % 4;
		if (!HenchmanFree(g_441284[next]->GetComponent()))
			return;
		HenchmanHide(g_44127c);
		HenchmanShow(next);
		auto text = Format(3072, 5 - St.HenchmanHits); // Mystman\n````%ld
		FloaterRelease(g_441278);
		g_441278 = Emit(1, g_441284[next]->GetComponent(), text, Forever);
	}

	void HenchmanNext(int, void*) // 0x4028c4: move every 4 s
	{
		HenchmanMove();
		KillTimer(g_441280);
		g_441280 = timer::set(4.0f, nullptr, HenchmanNext);
	}

	void HenchmenOff() // 0x4028f0
	{
		Msg(a_bump04, 13, 0.0f);
		Msg(a_bump05, 13, 0.0f);
		Msg(a_bump07, 13, 0.0f);
		Msg(a_bump06, 13, 0.0f);
		Activate(s_sink24, false);
		Activate(s_sink22, false);
		Activate(s_sink23, false);
		Activate(s_sink21, false);
		SeqOff(Seq441864);
		SeqOff(Seq44187c);
		SeqOff(Seq441894);
		SeqOff(Seq4418ac);
		g_44127c = -1;
		KillTimer(g_441280);
	}

	void HenchmenStart() // 0x4029bc
	{
		HenchmenOff();
		HenchmanMove();
		g_441280 = timer::set(4.0f, nullptr, HenchmanNext);
	}

	// 0x402668 - a_bump04..07: a hit on the henchman up; 5 hits win the mode; he throws a ball 0.75 s later
	void Rule_402668(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (g_44127c == -1)
			{
				ftlog::Line("Captain Hero rules: henchman hit with none up (0x402668)");
				return;
			}
			St.HenchmanHits++;
			SeqRun(*Seq4412a4[g_44127c], 0);
			ModeHit();
			if (St.HenchmanHits >= 5)
			{
				HenchmenOff();
				EndBattle(1);
				return;
			}
			KillTimer(g_441280);
			g_441280 = timer::set(0.75f, nullptr, HenchmanThrow);
			ScoreHit(caller, St.HenchmanHits * 10000);
			if (St.HenchmanHits == 1)
				Play(wave59);
			else if (St.HenchmanHits == 2)
				Play(wave91);
			else if (St.HenchmanHits == 3)
				Play(wave60);
		}
		else if (c == 1017)
			HenchmenOff();
	}

	// ---- the slingshots' pictures (0x4029e4, 0x402a2c) ----
	int g_4411f4 = 0, g_4411f8 = 0; // the left / right picture (0-5)
	int g_4412b4 = 0, g_4412b8 = 0; // their timers
	int g_4412c0 = 0, g_4412c4 = 0;

	void LeftSlingNext(int, void*) // 0x4029e4
	{
		KillTimer(g_4412b4);
		g_4411f4 = (g_4411f4 + 1) % 6;
		SeqShow(Seq441a10, g_4411f4);
		g_4412c0 = 1;
	}

	void RightSlingNext(int, void*) // 0x402a2c
	{
		KillTimer(g_4412b8);
		g_4411f8 = (g_4411f8 + 1) % 6;
		SeqShow(Seq441a28, g_4411f8);
		g_4412c4 = 1;
	}

	// 0x402a74 - a_rebo01 / a_rebo02 (the slingshots): a hit after the picture settled moves it on; 750 points and
	// the next of five sounds
	component_tag<TSound>* g_4412c8[5] = {&wave19, &wave20, &wave21, &wave22, &wave23};
	int g_4412bc = 0;

	void Rule_402a74(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		if (g_4412c0 && caller && !strcmp(caller->GroupName, "a_rebo01"))
		{
			g_4411f4 = (g_4411f4 + 1) % 6;
			SeqShow(Seq441a10, g_4411f4);
			KillTimer(g_4412b4);
			g_4412b4 = timer::set(0.2f, nullptr, LeftSlingNext);
			g_4412c0 = 0;
		}
		else if (g_4412c4 && caller && !strcmp(caller->GroupName, "a_rebo02"))
		{
			g_4411f8 = (g_4411f8 + 1) % 6;
			SeqShow(Seq441a28, g_4411f8);
			KillTimer(g_4412b8);
			g_4412b8 = timer::set(0.2f, nullptr, RightSlingNext);
			g_4412c4 = 0;
		}
		ScoreHit(caller, 750);
		Play(*g_4412c8[g_4412bc]);
		g_4412bc = (g_4412bc + 1) % 5;
	}

	void TargetHit(); // 0x4076d8: a target of the playfield hit (the mode's count)

	// ---- the two drop targets a_drop12 / a_drop11 (0x402bac - 0x402c88) ----
	int g_4412dc = 0, g_4412e0 = 0; // down

	void Drops11Up() // 0x402bac
	{
		Msg(a_drop12, 56, 0.0f);
		Msg(a_drop11, 56, 0.0f);
		g_4412dc = 0;
		g_4412e0 = 0;
	}

	// 0x402be8 / 0x402c88: 25,000, or 50,000 for the second of the pair; its light flashes
	void Rule_402be8(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			g_4412dc = 1;
			ScoreHit(caller, g_4412e0 ? 50000 : 25000);
			Msg(light_46, 4, 0.0f);
			Play(wave07);
			TargetHit();
		}
		else if (c == 1017)
			Drops11Up();
	}

	void Rule_402c88(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		g_4412e0 = 1;
		ScoreHit(caller, g_4412dc ? 50000 : 25000);
		Msg(light_47, 4, 0.0f);
		Play(wave07);
		TargetHit();
	}

	// ---- the four drop targets a_drop21..18 with the dyn01..04 animations (0x402d14 - 0x403028) ----
	int g_4412e4 = 0;                         // how many are down
	int g_449ce4[4] = {};                     // each one down
	int g_4412e8[4] = {20000, 40000, 60000, 80000};
	int g_4412f8 = 0;                         // mode 6's count
	int g_4412fc = 0;                         // a timer

	void Drops21Up() // 0x402d14
	{
		Msg(a_drop21, 56, 0.0f);
		Msg(a_drop20, 56, 0.0f);
		Msg(a_drop19, 56, 0.0f);
		Msg(a_drop18, 56, 0.0f);
		g_4412e4 = 0;
		for (auto& down : g_449ce4)
			down = 0;
	}

	void Drop21Parts(int n, component_tag_base** drop, component_tag_base** dyn) // 0x402d80
	{
		static component_tag_base* drops[4] = {&a_drop21, &a_drop20, &a_drop19, &a_drop18};
		static component_tag_base* dyns[4] = {&dyn01, &dyn02, &dyn03, &dyn04};
		*drop = drops[n - 1];
		*dyn = dyns[n - 1];
	}

	void Mode6Hit(); // 0x406c14

	void AnimMsg(component_tag_base& tag, int code, float value)
	{
		if (auto animation = dynamic_cast<TFT2Animation*>(tag.GetComponent()))
			animation->Ft2Message(code, value);
	}

	// 0x402e3c: drop target n down; the next value of the four (with `score`); its animation runs
	void Drop21Down(int n, int score)
	{
		component_tag_base *drop, *dyn;
		Drop21Parts(n, &drop, &dyn);
		if (score)
			ScoreHit(drop->GetComponent(), g_4412e8[std::min(g_4412e4, 3)]);
		g_449ce4[n - 1] = 1;
		g_4412e4++;
		AnimMsg(*dyn, 115, 0.0f);
		TargetHit();
		if (g_43d088 == 6 && g_4412f8 < 3)
			Mode6Hit();
		Play(wave77);
	}

	void Timer402f30(int, void*) // 0x402f30
	{
		KillTimer(g_4412fc);
		Drops21Up();
	}

	void Rule_402f50(MessageCode code, TPinballComponent*) // a_drop21
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Drop21Down(1, 1);
			if (g_43d088 == 6 && g_4412f8 < 3)
				Play(wave89);
		}
		else if (c == 1017)
		{
			Drops21Up();
			KillTimer(g_4412fc);
		}
	}

	void Rule_402fb4(MessageCode code, TPinballComponent*) // a_drop20
	{
		if (static_cast<int>(code) != 76)
			return;
		Drop21Down(2, 1);
		if (g_43d088 == 6 && g_4412f8 < 3)
			Play(wave91);
	}

	void Rule_402ff0(MessageCode code, TPinballComponent*) // a_drop19
	{
		if (static_cast<int>(code) == 76)
			Drop21Down(3, 1);
	}

	void Rule_40300c(MessageCode code, TPinballComponent*) // a_drop18
	{
		if (static_cast<int>(code) == 76)
			Drop21Down(4, 1);
	}

	// 0x403028: knock down the first one still up, without points
	void Drop21Next()
	{
		for (int n = 1; n <= 4; n++)
			if (!g_449ce4[n - 1])
			{
				component_tag_base *drop, *dyn;
				Drop21Parts(n, &drop, &dyn);
				Msg(*drop, 55, 0.0f);
				Drop21Down(n, 0);
				return;
			}
	}

	// ---- the spot targets a_spot19 / a_spot18 and their lights light_67 / light_66 (0x403090 - 0x40319c) ----
	void Spots19Off() // 0x403090
	{
		Msg(light_67, 17, 0.0f);
		Msg(light_66, 17, 0.0f);
	}

	void SkillLaneNext(); // 0x4041d8

	// 0x4030bc: with both lit, 40,000 and the skill shot's lane moves on (0x4041d8), both off; else 25,000. True when the
	// caller's light should light.
	bool Spot19Hit(TPinballComponent* caller)
	{
		TargetHit();
		if (LightLit(light_67) && LightLit(light_66))
		{
			ScoreHit(caller, 40000);
			Play(wave09);
			SkillLaneNext();
			Msg(light_67, 17, 0.0f);
			Msg(light_66, 17, 0.0f);
			return false;
		}
		Play(wave08);
		ScoreHit(caller, 25000);
		return true;
	}

	void Rule_403158(MessageCode code, TPinballComponent* caller) // a_spot19
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (Spot19Hit(caller))
				Msg(light_67, 17, 1.0f);
		}
		else if (c == 1017)
			Spots19Off();
	}

	void Rule_40319c(MessageCode code, TPinballComponent* caller) // a_spot18
	{
		if (static_cast<int>(code) == 76 && Spot19Hit(caller))
			Msg(light_66, 17, 1.0f);
	}

	void Rule_4031d0(MessageCode code, TPinballComponent* caller) // a_spot20
	{
		if (static_cast<int>(code) != 76)
			return;
		ScoreHit(caller, 20000);
		Msg(light_80, 7, 2.0f);
		TargetHit();
		Play(wave10);
	}

	// ---- a_spot06..08 (0x403218 - 0x403320): all three for 75,000 ----
	int g_449cf4[3] = {};

	void Spots06Clear() // 0x403218
	{
		for (auto& hit : g_449cf4)
			hit = 0;
	}

	void Spot06Hit(int n, TPinballComponent* caller) // 0x403234
	{
		g_449cf4[n - 1] = 1;
		if (g_449cf4[0] && g_449cf4[1] && g_449cf4[2])
		{
			ScoreHit(caller, 75000);
			Spots06Clear();
		}
		else
			ScoreHit(caller, 25000);
		TargetHit();
	}

	void Rule_403290(MessageCode code, TPinballComponent* caller) // a_spot06
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Spot06Hit(1, caller);
			Msg(light_09, 7, 1.0f);
			Play(wave34);
		}
		else if (c == 1017)
			Spots06Clear();
	}

	void Rule_4032e0(MessageCode code, TPinballComponent* caller) // a_spot07
	{
		if (static_cast<int>(code) != 76)
			return;
		Spot06Hit(2, caller);
		Msg(light_50, 7, 1.0f);
		Play(wave37);
	}

	void Rule_403320(MessageCode code, TPinballComponent* caller) // a_spot08
	{
		if (static_cast<int>(code) != 76)
			return;
		Spot06Hit(3, caller);
		Msg(light_07, 7, 1.0f);
		Play(wave36);
	}

	// ---- a_spot02..05 and light_58..55 (0x403360 - 0x4034f0): all four bring up a hidden target ----
	int g_449d00[4] = {};

	void Spots02Clear() // 0x403360
	{
		for (auto& hit : g_449d00)
			hit = 0;
		Msg(light_58, 17, 0.0f);
		Msg(light_57, 17, 0.0f);
		Msg(light_56, 17, 0.0f);
		Msg(light_55, 17, 0.0f);
	}

	bool HiddenTargetUp(); // 0x403634

	void Spot02Hit(int n, TPinballComponent* caller) // 0x4033c4
	{
		static component_tag<TLight>* lights[4] = {&light_58, &light_57, &light_56, &light_55};
		g_449d00[n - 1] = 1;
		Msg(*lights[n - 1], 17, 1.0f);
		if (g_449d00[0] && g_449d00[1] && g_449d00[2] && g_449d00[3])
		{
			ScoreHit(caller, 75000);
			Spots02Clear();
			if (!HiddenTargetUp())
				Play(wave11);
		}
		else
		{
			ScoreHit(caller, 25000);
			Play(wave11);
		}
		TargetHit();
	}

	void Rule_40348c(MessageCode code, TPinballComponent* caller) // a_spot02
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			Spot02Hit(1, caller);
		else if (c == 1017)
			Spots02Clear();
	}

	void Rule_4034b8(MessageCode code, TPinballComponent* caller) // a_spot03
	{
		if (static_cast<int>(code) == 76)
			Spot02Hit(2, caller);
	}

	void Rule_4034d4(MessageCode code, TPinballComponent* caller) // a_spot04
	{
		if (static_cast<int>(code) == 76)
			Spot02Hit(3, caller);
	}

	void Rule_4034f0(MessageCode code, TPinballComponent* caller) // a_spot05
	{
		if (static_cast<int>(code) == 76)
			Spot02Hit(4, caller);
	}

	// ---- the hidden targets a_drop13..17 (0x40350c - 0x4037f4): down until four spot targets bring one up ----
	int g_449d10[5] = {};                 // each one down
	int g_441300[5] = {};                 // their "Hidden Target" floaters
	int g_441314[5] = {0, 1, 2, 3, 4};    // the order they come up in (the one up goes to the end)
	component_tag_base* HiddenTargets[5] = {&a_drop13, &a_drop17, &a_drop15, &a_drop16, &a_drop14};

	void HiddenTargetsDown() // 0x40350c
	{
		for (auto& down : g_449d10)
			down = 1;
		Msg(a_drop13, 55, 0.0f);
		Msg(a_drop17, 55, 0.0f);
		Msg(a_drop15, 55, 0.0f);
		Msg(a_drop16, 55, 0.0f);
		Msg(a_drop14, 55, 0.0f);
		for (auto& floater : g_441300)
			FloaterRelease(floater);
	}

	void HiddenTargetHit(int n, TPinballComponent* caller) // 0x4035a0
	{
		g_449d10[n - 1] = 1;
		ScoreHit(caller, 100000);
		TargetHit();
		FloaterRelease(g_441300[n - 1]);
	}

	// 0x403634: the first one down (in the order) comes up, with its floater
	bool HiddenTargetUp()
	{
		int at = -1, which = 0;
		for (int i = 0; i < 5; i++)
			if (g_449d10[g_441314[i]])
			{
				at = i;
				which = g_441314[i];
				break;
			}
		if (at < 0)
			return false;
		for (int i = at; i < 4; i++)
			g_441314[i] = g_441314[i + 1];
		g_441314[4] = which;
		auto target = HiddenTargets[which];
		Msg(*target, 56, 0.0f);
		g_449d10[which] = 0;
		Play(wave12);
		FloaterRelease(g_441300[which]);
		g_441300[which] = EmitId(1, target->GetComponent(), 3002, Forever); // Hidden Target
		return true;
	}

	void Rule_403734(MessageCode code, TPinballComponent* caller) // a_drop13
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			HiddenTargetHit(1, caller);
			Play(wave14);
		}
		else if (c == 1017)
			HiddenTargetsDown();
	}

	template <int N>
	void Rule_HiddenTarget(MessageCode code, TPinballComponent* caller) // 0x403770 / 0x40379c / 0x4037c8 / 0x4037f4
	{
		if (static_cast<int>(code) != 76)
			return;
		HiddenTargetHit(N, caller);
		Play(wave14);
	}

	// 0x403820 - a_spot09..12: 5,000; in mode 1 25,000 and the ball is marked (+0x140 = 1)
	void Rule_403820(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		TargetHit();
		if (g_43d088 != 1)
		{
			ScoreHit(caller, 5000);
			Play(wave96);
			return;
		}
		Play(wave43);
		ScoreHit(caller, 25000);
		if (auto ball = CollisionBall())
			ball->Ft2Tag = 1;
	}

	// ---- the Quake targets: nine pairs a_drop01..09 / a_drop10,23,22,24,26,27,28,47,48 that swap every 0.2 s,
	// with light_81..89 (0x4038b4 - 0x403f10). Mode 1 (Quake) counts them on the quake bar ----
	int g_441328 = 0;        // how many hit
	int g_44132c[9] = {};    // each one hit (turns round with the targets)
	int g_441350 = 0;        // the swap timer
	int g_441354 = 0;        // which of the pair is up
	int g_449d24 = 0;        // the "Quake n" floater
	component_tag_base* g_44135c[9] = {&a_drop01, &a_drop02, &a_drop03, &a_drop04, &a_drop05, &a_drop06,
	                                   &a_drop07, &a_drop08, &a_drop09};
	component_tag_base* g_441380[9] = {&a_drop10, &a_drop23, &a_drop22, &a_drop24, &a_drop26, &a_drop27,
	                                   &a_drop28, &a_drop47, &a_drop48};
	component_tag<TLight>* g_4413a4[9] = {&light_81, &light_82, &light_83, &light_84, &light_85, &light_86,
	                                      &light_87, &light_88, &light_89};

	void QuakeSwap(int, void*) // 0x4038b4
	{
		g_441354 = !g_441354;
		if (!g_441354)
		{
			auto last = g_44132c[8];
			for (int i = 8; i > 0; i--)
				g_44132c[i] = g_44132c[i - 1];
			g_44132c[0] = last;
			for (int i = 0; i < 9; i++)
			{
				if (!g_44132c[i])
				{
					Msg(*g_44135c[i], 56, 0.0f);
					Msg(*g_4413a4[i], 17, 1.0f);
				}
				Msg(*g_441380[i], 55, 0.0f);
			}
		}
		else
		{
			for (int i = 0; i < 9; i++)
			{
				Msg(*g_4413a4[i], 17, 0.0f);
				if (!g_44132c[i])
					Msg(*g_441380[i], 56, 0.0f);
				Msg(*g_44135c[i], 55, 0.0f);
			}
		}
		KillTimer(g_441350);
		g_441350 = timer::set(0.2f, nullptr, QuakeSwap);
	}

	void QuakeSwapStart() // 0x403a14
	{
		if (!g_441350)
			g_441350 = timer::set(0.2f, nullptr, QuakeSwap);
	}

	void QuakeSwapStop() // 0x403a38
	{
		KillTimer(g_441350);
	}

	void QuakeReset() // 0x403a54
	{
		for (int i = 0; i < 9; i++)
		{
			Msg(*g_44135c[i], 56, 0.0f);
			Msg(*g_441380[i], 55, 0.0f);
			Msg(*g_4413a4[i], 17, 1.0f);
			g_44132c[i] = 0;
		}
		g_441328 = 0;
		g_441354 = 0;
		QuakeSwapStop();
	}

	// 0x403aec: Quake target n hit
	void QuakeHit(int n, TPinballComponent* caller, component_tag<TLight>& light)
	{
		static component_tag<TLight>* bars[9] = {&quake_bar01, &quake_bar02, &quake_bar03, &quake_bar04,
		                                        &quake_bar05, &quake_bar06, &quake_bar07, &quake_bar08,
		                                        &quake_bar09};
		g_44132c[n - 1] = 1;
		g_441328++;
		if (g_43d088 == 1)
		{
			if (g_441328 >= 1 && g_441328 <= 9)
				Msg(*bars[g_441328 - 1], 17, 1.0f);
			auto text = Format(3068, 9 - g_441328); // Quake\n```%ld
			FloaterRelease(g_449d24);
			g_449d24 = Emit(1, a_spot11.GetComponent(), text, Forever);
		}
		TargetHit();
		if (g_441328 == 9)
		{
			if (g_43d088 != 1)
			{
				QuakeReset();
				ScoreHit(caller, 150000);
				Play(wave95);
			}
			else
			{
				ScoreHit(caller, 75000);
				EndBattle(1);
			}
		}
		else if (g_43d088 != 1)
		{
			ScoreHit(caller, 25000);
			Play(wave94);
		}
		else
		{
			ScoreHit(caller, 75000);
			if (g_441328 == 1 || g_441328 == 5)
				Play(wave51);
			else if (g_441328 == 3 || g_441328 == 7)
				Play(wave91);
			else
				Play(wave94);
		}
		Msg(light, 17, 0.0f);
	}

	template <int N>
	void Rule_Quake(MessageCode code, TPinballComponent* caller) // 0x403e00 (with the reset), 0x403e30 - 0x403f10
	{
		static component_tag<TLight>* lights[9] = {&light_81, &light_82, &light_83, &light_84, &light_85,
		                                          &light_86, &light_87, &light_88, &light_89};
		auto c = static_cast<int>(code);
		if (c == 76)
			QuakeHit(N, caller, *lights[N - 1]);
		else if (c == 1017 && N == 1)
			QuakeReset();
	}

	// ---- the mode targets a_drop29..46 (0x403f30 - 0x403fa8) ----
	component_tag_base* g_4413c8[18] = {&a_drop29, &a_drop30, &a_drop31, &a_drop32, &a_drop33, &a_drop34,
	                                    &a_drop35, &a_drop36, &a_drop37, &a_drop38, &a_drop39, &a_drop40,
	                                    &a_drop41, &a_drop42, &a_drop43, &a_drop44, &a_drop45, &a_drop46};

	void Drops29Up() // 0x403f30: the ones not hit yet up
	{
		for (int i = 0; i < 18; i++)
			if (!St.Drop29Hit[i])
				Msg(*g_4413c8[i], 56, 0.0f);
	}

	void Drops29Down() // 0x403f6c
	{
		for (int i = 0; i < 18; i++)
			if (!St.Drop29Hit[i])
				Msg(*g_4413c8[i], 55, 0.0f);
	}

	// 0x403fa8 - a_drop29..46: counted for the player; 50,000; the ball is marked (+0x140 = 2)
	void Rule_403fa8(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			int hit = 0;
			for (int i = 0; i < 18; i++)
			{
				if (caller && g_4413c8[i]->GetComponent() &&
					!strcmp(g_4413c8[i]->GetComponent()->GroupName, caller->GroupName))
					St.Drop29Hit[i] = 1;
				hit += St.Drop29Hit[i];
			}
			if (hit == 3)
				Play(wave57);
			else if (hit == 5 || hit == 12)
				Play(wave91);
			else if (hit == 7 || hit == 10 || hit == 17)
				Play(wave92);
			else if (hit == 18)
				Play(wave93);
			else
				Play(wave07);
			SeqRun(Seq441744, 0);
			SeqOff(Seq44175c);
			if (auto ball = CollisionBall())
				ball->Ft2Tag = 2;
			TargetHit();
			ScoreHit(caller, 50000);
		}
		else if (c == 1017)
			Drops29Down();
	}

	// 0x4040d8 - a sink with no rule of its own: put the ball straight out
	void Rule_4040d8(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) == 76)
			Msg(caller, 67, -1.0f);
	}

	// ---- the skill shot's lanes: light_a5..a7 say which sink gives the ball back (0x4040f8 - 0x4041fc) ----
	int g_441410 = 0;

	void SkillLane(int lane) // 0x4040f8
	{
		g_441410 = lane;
		Msg(light_a5, 17, lane == 0 ? 1.0f : 0.0f);
		Msg(light_a6, 17, lane == 1 ? 1.0f : 0.0f);
		Msg(light_a7, 17, lane == 2 ? 1.0f : 0.0f);
	}

	void SkillLaneFirst() // 0x4041c8
	{
		SkillLane(0);
	}

	void SkillLaneNext() // 0x4041d8
	{
		g_441410 = (g_441410 + 1) % 3;
		SkillLane(g_441410);
	}

	void SkillReturn() // 0x4041fc
	{
		if (g_441410 == 0)
			Msg(s_sink09, 67, 0.5f);
		else if (g_441410 == 1)
			Msg(s_sink11, 67, 0.5f);
		else if (g_441410 == 2)
			Msg(s_sink12, 67, 0.5f);
	}

	void SinkEntered();          // 0x407738
	void SinkFlash(float secs);  // 0x40859c

	// 0x404258 - s_sink14: 50,000; collects the extra ball when light_59 is lit; out through s_sink06
	void Rule_404258(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		ScoreHit(caller, 50000);
		SinkEntered();
		if (LightLit(light_59))
		{
			Table()->ExtraBalls++; // +0x15d
			g_43d080 = 1;
			Msg(light_59, 17, 0.0f);
			Play(wave15);
			FloaterRelease(g_44125c);
			EmitId(1, s_sink14.GetComponent(), 3004, 3.0f); // EXTRA BALL!!!
		}
		else if (g_43d088 == 6 && g_4412f8 < 3)
			Play(wave90);
		else
			Play(wave16);
		SinkFlash(1.0f);
		Msg(s_sink06, 67, 1.0f);
	}

	// ---- s_sink05 / s_sink04 (0x404344, 0x404470): both for 125,000 and boosted bumpers; out through s_sink03 ----
	int g_441414 = 0, g_441418 = 0;

	void Sink05Pair(TPinballComponent* caller, component_tag<TLight>& light, bool text)
	{
		if (g_441414 && g_441418)
		{
			ScoreHit(caller, 125000);
			Msg(light_46, 28, 0.0f);
			Msg(light_47, 28, 0.0f);
			PopRaise();
			Drops11Up();
			g_441418 = 0;
			g_441414 = 0;
			if (text)
				EmitId(1, s_sink05.GetComponent(), 3005, 3.0f); // Bumpers Boosted!
		}
		else
		{
			ScoreHit(caller, 60000);
			Msg(light, 27, 0.0f);
		}
		SinkFlash(1.0f);
		Msg(s_sink03, 67, -1.0f);
	}

	void Rule_404344(MessageCode code, TPinballComponent* caller) // s_sink05
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave04);
			g_441414 = 1;
			SinkEntered();
			Sink05Pair(caller, light_46, true);
		}
		else if (c == 1017)
		{
			Msg(light_46, 28, 0.0f);
			Msg(light_47, 28, 0.0f);
			g_441414 = 0;
		}
	}

	void Rule_404470(MessageCode code, TPinballComponent* caller) // s_sink04
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave04);
			g_441418 = 1;
			SinkEntered();
			Sink05Pair(caller, light_47, false);
		}
		else if (c == 1017)
			g_441418 = 0;
	}

	// ---- s_kout02: the good deeds (0x404558, 0x4045a4) ----
	int g_44141c[18] = {3007, 3008, 3009, 3010, 3011, 3012, 3013, 3014, 3015, 3016, 3017, 3018, 3019, 3020,
	                    3021, 3022, 3023, 3024};
	int g_441464 = 0;      // the next deed
	int g_441468 = 30000;  // its points
	int g_44146c = 0;      // the text timer
	int g_441470[18] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}; // shuffled on a new game (0x4074ef)
	int g_449d28 = 0;      // the "Be A Hero!" floater

	void BeAHero(int, void*) // 0x404558
	{
		KillTimer(g_44146c);
		FloaterRelease(g_449d28);
		g_449d28 = EmitId(1, s_kout02.GetComponent(), 3006, Forever); // Be A Hero!
	}

	// 0x4045a4 - s_kout02: 30,000 up to 150,000 by 10,000; the next good deed for 3 s
	void Rule_4045a4(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			auto deed = g_441464;
			Play(wave97);
			g_441464 = (g_441464 + 1) % 18;
			ScoreHit(caller, g_441468);
			if (g_441468 < 150000)
				g_441468 += 10000;
			Msg(light_78, 7, 2.0f);
			Msg(light_79, 7, 2.0f);
			Msg(s_kout02, 66, 2.0f);
			FloaterRelease(g_449d28);
			EmitId(1, s_kout02.GetComponent(), g_44141c[g_441470[deed]], 3.0f);
			KillTimer(g_44146c);
			g_44146c = timer::set(3.0f, nullptr, BeAHero);
		}
		else if (c == 1017)
		{
			g_441468 = 30000;
			KillTimer(g_44146c);
			FloaterRelease(g_449d28);
			g_449d28 = EmitId(1, s_kout02.GetComponent(), 3006, Forever);
		}
	}

	// 0x4046fc: a weighted roll of the six awards (50 / 25 / 15 / 5 / 3 / 2 in 100); the last (5) only on the
	// last ball
	int g_4414b8[6] = {50, 25, 15, 5, 3, 2};

	void AwardRoll(int* award)
	{
		auto roll = Rand() % 100;
		int i = 0;
		for (; i < 6; i++)
		{
			if (roll < g_4414b8[i])
				break;
			roll -= g_4414b8[i];
		}
		if (i >= 6)
			i = 0;
		if (Table()->BallCount > 1 && i == 5) // +0x155 balls left
			i = 0;
		*award = i;
	}

	// ---- s_sink03: the Mystery Award and the Super Jackpot multiplier (0x404768 - 0x40496c) ----
	int g_4414d0[6] = {3025, 3026, 3027, 3028, 3029, 3030};
	int g_44160c = 1;  // the Super Jackpot multiplier (up to 5)
	int g_4414e8 = 0;  // light_74: 0 off, 2 flashing, 1 lit
	int g_4414ec = 0;  // its timer

	void RepairAll(); // 0x408838
	void MysteryOff(); // 0x404934

	void MysteryAward() // 0x404768
	{
		int award;
		AwardRoll(&award);
		EmitId(1, s_sink03.GetComponent(), g_4414d0[award], 3.0f);
		MysteryOff();
		switch (award)
		{
		case 0: ScoreHit(nullptr, 50000); break;
		case 1: ScoreHit(nullptr, 100000); break;
		case 2: ScoreHit(nullptr, 1000000); break;
		case 3: RepairAll(); break;
		case 4: PopMax(); break;
		case 5:
			Table()->ExtraBalls++;
			g_43d080 = 1;
			break;
		default: break;
		}
	}

	// 0x404840 - s_sink03: the Mystery Award when light_74 is lit, else the Super Jackpot multiplier up
	void Rule_404840(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave32);
			SinkEntered();
			if (LightLit(light_74))
				MysteryAward();
			else if (g_44160c < 5)
			{
				g_44160c++;
				EmitId(1, s_sink03.GetComponent(), 3031, 3.0f); // Super Jackpot Multiplier Increased
				Play(wave41);
			}
			SinkFlash(1.0f);
			Msg(s_sink03, 67, -1.0f);
		}
		else if (c == 1017)
		{
			g_44160c = 1;
			MysteryOff();
		}
	}

	void MysterySteady(int, void*) // 0x4048f0: after 5 s flashing, lit
	{
		if (g_4414e8 == 2)
		{
			g_4414e8 = 1;
			Msg(light_74, 27, 0.0f);
		}
		KillTimer(g_4414ec);
	}

	void MysteryOff() // 0x404934
	{
		Msg(light_74, 28, 0.0f);
		KillTimer(g_4414ec);
		g_4414e8 = 0;
	}

	void MysteryLight() // 0x40496c
	{
		MysteryOff();
		g_4414e8 = 2;
		Msg(light_74, 4, 1.0f);
		g_4414ec = timer::set(5.0f, nullptr, MysterySteady);
	}

	// ---- the other sinks (0x4049ac - 0x404c78) ----
	int g_449d2c = 50000; // s_sink13's value
	TBall* g_449d48[3] = {}; // the balls Slime Man's kickouts hold (mode 4)
	int g_4415b0 = 0;

	// 0x4049ac - s_sink13: 50,000 more each time while light_48 is lit (up to 250,000); in mode 4 the kickouts fire
	void Rule_4049ac(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		Play(wave27);
		SinkEntered();
		if (LightLit(light_48))
		{
			if (g_449d2c < 250000)
				g_449d2c += 50000;
		}
		else
			g_449d2c = 50000;
		ScoreHit(caller, g_449d2c);
		Msg(light_48, 9, 10.0f);
		Msg(s_sink07, 67, 1.0f);
		if (g_43d088 == 4)
		{
			for (auto& held : g_449d48)
				held = nullptr;
			g_4415b0 = 0;
			Play(wave70);
			Msg(s_kout04, 66, 0.0f);
			Msg(s_kout03, 66, 0.0f);
			Msg(s_kout05, 66, 0.0f);
		}
	}

	void Rule_404aac(MessageCode code, TPinballComponent*) // s_sink07
	{
		if (static_cast<int>(code) == 76)
			Msg(s_sink07, 67, 1.0f);
	}

	void Rule_404ad0(MessageCode code, TPinballComponent*) // s_sink08: the skill shot's sink
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			SinkEntered();
			SkillReturn();
		}
		else if (c == 1017)
		{
			SkillLane(1);
			Msg(light_a8, 17, 1.0f);
		}
	}

	void Rule_404b10(MessageCode code, TPinballComponent*) // s_sink09
	{
		if (static_cast<int>(code) != 76)
			return;
		SinkEntered();
		SkillReturn();
	}

	// 0x404b28 - s_sink10: 25,000 and the extra ball lit at s_sink14 (once a game)
	void Rule_404b28(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		ScoreHit(caller, 25000);
		Play(wave32);
		if (!g_43d080)
		{
			FloaterRelease(g_44125c);
			g_44125c = EmitId(1, s_sink14.GetComponent(), 3055, Forever); // Extra Ball Available
			Msg(light_59, 17, 1.0f);
		}
		Msg(s_sink03, 67, 1.0f);
	}

	void Rule_404bbc(MessageCode code, TPinballComponent*) // s_sink11
	{
		if (static_cast<int>(code) == 76)
			Msg(s_sink11, 67, 1.0f);
	}

	void Rule_404be0(MessageCode code, TPinballComponent*) // s_sink12
	{
		if (static_cast<int>(code) == 76)
			Msg(s_sink12, 67, 1.0f);
	}

	// 0x404c04 - s_sink15: wins mode 1 (250,000), else 50,000; out through s_sink14
	void Rule_404c04(MessageCode code, TPinballComponent*)
	{
		if (static_cast<int>(code) != 76)
			return;
		if (g_43d088 == 1)
		{
			ScoreHit(s_sink15.GetComponent(), 250000);
			EndBattle(1);
		}
		else
		{
			ScoreHit(s_sink15.GetComponent(), 50000);
			Play(wave32);
		}
		SinkEntered();
		Msg(s_sink14, 67, 2.0f);
	}

	// 0x404c78 - s_sink20 (the lighthouse): 70,000 and the spotlight goes round
	void Rule_404c78(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			SinkEntered();
			ScoreHit(caller, 70000);
			Play(wave28);
			SeqRun(Seq441510, 0);
			SinkFlash(1.0f);
			Msg(s_sink03, 67, -1.0f);
		}
		else if (c == 1017)
			SeqFirst(Seq441510);
	}

	// ---- the forcefields over the outlanes and the s_sink30 lock (0x404cf0 - 0x405018) ----
	int g_441528 = 0, g_44152c = 0; // the forcefields' timers
	int g_441530 = 0, g_441534 = 0; // s_sink30's timer and its lights' blink

	void LeftForcefieldOff(int, void*);
	void RightForcefieldOff(int, void*);

	void LeftForcefieldOn() // 0x404cf0: s_kick02 on for 60 s
	{
		Activate(s_kick02, true);
		AnimMsg(left_forcefield, 119, 0.0f);
		AnimMsg(left_forcefield, 115, 2.0f);
		KillTimer(g_441528);
		g_441528 = timer::set(60.0f, nullptr, LeftForcefieldOff);
		Play(wave84);
	}

	void RightForcefieldOn() // 0x404d5c: s_kick01
	{
		Activate(s_kick01, true);
		AnimMsg(right_forcefield, 119, 0.0f);
		AnimMsg(right_forcefield, 115, 2.0f);
		KillTimer(g_44152c);
		g_44152c = timer::set(60.0f, nullptr, RightForcefieldOff);
		Play(wave84);
	}

	void LeftForcefieldOff(int, void*) // 0x404dc8
	{
		Activate(s_kick02, false);
		AnimMsg(left_forcefield, 119, -1.0f);
		AnimMsg(left_forcefield, 117, -1.0f);
		KillTimer(g_441528);
	}

	void RightForcefieldOff(int, void*) // 0x404e18
	{
		Activate(s_kick01, false);
		AnimMsg(right_forcefield, 119, -1.0f);
		AnimMsg(right_forcefield, 117, -1.0f);
		KillTimer(g_44152c);
	}

	void LockOff(int, void*);
	void LockBlink(int, void*);

	void LockOn(int seconds) // 0x404e68: s_sink30 catches balls for a while
	{
		Activate(s_sink30, true);
		Msg(light_68, 17, 1.0f);
		KillTimer(g_441530);
		g_441530 = timer::set(static_cast<float>(seconds), nullptr, LockOff);
		KillTimer(g_441534);
		g_441534 = timer::set(0.3f, nullptr, LockBlink);
		Play(wave84);
	}

	void LockOff(int, void*) // 0x404eec
	{
		Activate(s_sink30, false);
		Msg(light_68, 17, 0.0f);
		Msg(light_69, 17, 0.0f);
		KillTimer(g_441530);
		KillTimer(g_441534);
	}

	void LockBlink(int, void*) // 0x404f50: light_68 and light_69 by turns
	{
		if (LightLit(light_68))
		{
			Msg(light_68, 17, 0.0f);
			Msg(light_69, 17, 1.0f);
		}
		else if (LightLit(light_69))
		{
			Msg(light_68, 17, 1.0f);
			Msg(light_69, 17, 0.0f);
		}
		KillTimer(g_441534);
		g_441534 = timer::set(0.3f, nullptr, LockBlink);
	}

	bool LockLit() // 0x404fec
	{
		return LightLit(light_68) || LightLit(light_69);
	}

	void Rule_405018(MessageCode code, TPinballComponent*) // s_sink30
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			Msg(s_sink30, 67, 0.5f);
		else if (c == 1017)
			LockOff(0, nullptr);
	}

	// ---- the top lanes a_roll01..05 and light_63, light_51, light_64, light_65 (0x405054 - 0x40552c) ----
	int g_441538 = 0; // the next of the three awards

	bool TopLanesDone() // 0x405054
	{
		return LightSteady(light_63) && LightSteady(light_51) && LightSteady(light_64) && LightSteady(light_65);
	}

	void TopLanesFlash() // 0x4050a0
	{
		Msg(light_63, 17, 0.0f);
		Msg(light_51, 17, 0.0f);
		Msg(light_64, 17, 0.0f);
		Msg(light_65, 17, 0.0f);
		Msg(light_63, 7, 3.0f);
		Msg(light_51, 7, 3.0f);
		Msg(light_64, 7, 3.0f);
		Msg(light_65, 7, 3.0f);
	}

	void LaneLight(component_tag<TLight>& light, int now, int want) // 0x405148 / 0x405630
	{
		if (want != now)
			Msg(light, 17, static_cast<float>(want));
	}

	// 0x405174: the flippers move the lit top lanes round (-1 left, 1 right); not while they flash
	void TopLanesTurn(int way)
	{
		if (LightFlashing(light_63))
			return;
		int a = LightLit(light_63), b = LightLit(light_51), c = LightLit(light_64), d = LightLit(light_65);
		if (way == -1)
		{
			LaneLight(light_63, a, b);
			LaneLight(light_51, b, c);
			LaneLight(light_64, c, d);
			LaneLight(light_65, d, a);
		}
		else if (way == 1)
		{
			LaneLight(light_63, a, d);
			LaneLight(light_51, b, a);
			LaneLight(light_64, c, b);
			LaneLight(light_65, d, c);
		}
	}

	void TopLanesAward() // 0x405274: a forcefield, the other, or the lock for 60 s, in turn
	{
		if (g_441538 == 0)
			RightForcefieldOn();
		else if (g_441538 == 1)
			LeftForcefieldOn();
		else if (g_441538 == 2)
			LockOn(60);
		g_441538 = (g_441538 + 1) % 3;
	}

	void TopLanesAwardsOff() // 0x4052b4
	{
		LeftForcefieldOff(0, nullptr);
		RightForcefieldOff(0, nullptr);
		LockOff(0, nullptr);
	}

	// 0x4052e0 - 0x40552c: a lane lights its light; all four: 50,000 and the next award
	bool TopLane(component_tag<TLight>& light, TPinballComponent* caller)
	{
		Msg(light, 17, 1.0f);
		if (!TopLanesDone())
			return false;
		TopLanesFlash();
		ScoreHit(caller, 50000);
		TopLanesAward();
		return true;
	}

	void Rule_4052e0(MessageCode code, TPinballComponent* caller) // a_roll01
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (TopLane(light_63, caller))
				return;
			ScoreHit(caller, 10000);
			Play(wave05);
		}
		else if (c == 1017)
		{
			Msg(light_63, 17, 0.0f);
			TopLanesAwardsOff();
		}
	}

	void Rule_40536c(MessageCode code, TPinballComponent* caller) // a_roll02
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (TopLane(light_63, caller))
				return;
			ScoreHit(caller, 10000);
			Play(wave06);
		}
		else if (c == 1017)
			Msg(light_63, 17, 0.0f);
	}

	void Rule_4053f4(MessageCode code, TPinballComponent* caller) // a_roll03
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (TopLane(light_51, caller))
				return;
			ScoreHit(caller, 5000);
			Play(wave06);
		}
		else if (c == 1017)
			Msg(light_51, 17, 0.0f);
	}

	void Rule_40547c(MessageCode code, TPinballComponent* caller) // a_roll04: 10,000 the first time each ball
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (TopLane(light_64, caller))
				return;
			if (!g_43d084)
			{
				g_43d084 = 1;
				ScoreHit(caller, 10000);
			}
			else
				ScoreHit(caller, 5000);
			Play(wave06);
		}
		else if (c == 1017)
			Msg(light_64, 17, 0.0f);
	}

	void Rule_40552c(MessageCode code, TPinballComponent* caller) // a_roll05
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (TopLane(light_65, caller))
				return;
			ScoreHit(caller, 20000);
			Play(wave05);
		}
		else if (c == 1017)
			Msg(light_65, 17, 0.0f);
	}

	// ---- the lanes a_roll06..08 and light_60..62: the score multiplier (0x4055b4 - 0x405898) ----
	bool MultLanesDone() // 0x4055b4
	{
		return LightLit(light_60) && LightLit(light_61) && LightLit(light_62);
	}

	void MultLanesOff() // 0x4055f0
	{
		Msg(light_60, 17, 0.0f);
		Msg(light_61, 17, 0.0f);
		Msg(light_62, 17, 0.0f);
	}

	void MultLanesTurn(int way) // 0x40565c
	{
		int a = LightLit(light_60), b = LightLit(light_61), c = LightLit(light_62);
		if (way == -1)
		{
			LaneLight(light_60, a, b);
			LaneLight(light_61, b, c);
			LaneLight(light_62, c, a);
		}
		else if (way == 1)
		{
			LaneLight(light_60, a, c);
			LaneLight(light_61, b, a);
			LaneLight(light_62, c, b);
		}
	}

	// 0x405710 / 0x4057ec / 0x405898: all three lit: the multiplier up (to 5), shown in box 13
	void MultLane(component_tag<TLight>& light, TPinballComponent* caller)
	{
		Msg(light, 17, 1.0f);
		if (MultLanesDone())
		{
			auto t = Table();
			if (Multiplier < 5) // +0x12d
				Multiplier++;
			Box(13, Format(3049, Multiplier), Forever); // x%ld
			MultLanesOff();
		}
		ScoreHit(caller, 3500);
		Play(wave06);
	}

	void Rule_405710(MessageCode code, TPinballComponent* caller) // a_roll06
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			MultLane(light_60, caller);
		else if (c == 1017)
		{
			MultLanesOff();
			Multiplier = 1;
			BoxClear(13);
		}
	}

	void Rule_4057ec(MessageCode code, TPinballComponent* caller) // a_roll07
	{
		if (static_cast<int>(code) == 76)
			MultLane(light_61, caller);
	}

	void Rule_405898(MessageCode code, TPinballComponent* caller) // a_roll08
	{
		if (static_cast<int>(code) == 76)
			MultLane(light_62, caller);
	}

	// ---- mode 5, Mr. Pling: a_rebo03..05 (0x405944) and s_ramp02 (0x405ac4) ----
	int g_44153c = 0; // the "Mr. Pling n" floater

	void PlingText()
	{
		auto text = Format(3076, 8 - St.PlingHits); // Mr. Pling\n````%ld
		FloaterRelease(g_44153c);
		g_44153c = Emit(1, a_drop12.GetComponent(), text, Forever);
	}

	// 0x405944 - a_rebo03 / a_rebo05 mark the ball (+0x140 = 5); a_rebo04 is Mr. Pling: 8 hits win mode 5
	void Rule_405944(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (caller && (!strcmp(caller->GroupName, "a_rebo03") || !strcmp(caller->GroupName, "a_rebo05")))
			{
				if (auto ball = CollisionBall())
					ball->Ft2Tag = 5;
				Play(wave78);
				return;
			}
			if (++St.PlingHits >= 8)
			{
				EndBattle(1);
				return;
			}
			PlingText();
			SeqFirst(Seq4419ac);
			SeqRun(Seq4419ac, 0);
			ScoreHit(a_drop12.GetComponent(), 50000);
			if (St.PlingHits == 1)
				Play(wave82);
			else if (St.PlingHits == 4)
				Play(wave91);
			else
				Play(wave07);
		}
		else if (c == 1017)
		{
			Activate(a_rebo03, false);
			Activate(a_rebo05, false);
			Activate(a_rebo04, false);
			FloaterRelease(g_44153c);
		}
	}

	// 0x405ac4 - s_ramp02: the mode's sound; in mode 5 a marked ball is caught and Mr. Pling's bumpers come on
	void Rule_405ac4(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 86)
		{
			switch (g_43d088)
			{
			case 1: Play(wave49); break;
			case 2: Play(wave57); break;
			case 3: Play(wave65); break;
			case 4: Play(wave74); break;
			default: break;
			}
		}
		else if (c != 87)
			return;
		auto ball = CollisionBall();
		if (g_43d088 != 5 || !ball || ball->Ft2Tag != 5)
			return;
		BallDisable(ball);
		Table()->MultiballCount--; // +0x161
		SeqFirst(Seq4419ac);
		SeqRun(Seq4419ac, 0);
		Activate(a_rebo03, true);
		Activate(a_rebo05, true);
		Activate(a_rebo04, true);
		PlingText();
	}

	// ---- downtown_ramp (0x405bf8): 30,000 more each time while light_49 is lit ----
	int g_441540 = 30000;
	void Mode6Ramp(); // 0x408638

	void Rule_405bf8(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 88)
		{
			if (!g_43d084)
			{
				g_43d084 = 1;
				ScoreHit(light_49.GetComponent(), 25000);
			}
		}
		else if (c == 86)
		{
			switch (g_43d088)
			{
			case 1: Play(wave50); break;
			case 2: Play(wave58); break;
			case 3: Play(wave64); break;
			case 4: Play(wave75); break;
			case 5: Play(wave83); break;
			default: break;
			}
			if (!g_441250)
			{
				g_441250 = 1; // the launch goes round the ramp once
				return;
			}
			if (g_43d088 == 6 && g_4412f8 < 3)
			{
				Mode6Ramp();
				return;
			}
			if (LightLit(light_49))
			{
				g_441540 += 30000;
				ScoreHit(a_spot18.GetComponent(), g_441540);
				Play(wave29);
			}
			else
			{
				g_441540 = 30000;
				ScoreHit(a_spot18.GetComponent(), g_441540);
				Play(wave39);
			}
			Msg(light_49, 9, 10.0f);
		}
		else if (c == 1017)
		{
			g_441540 = 30000;
			g_441250 = 0;
		}
	}

	// ---- the flippers (0x405d80, 0x405da0): turn the lanes' lights ----
	void LeftFlipperBattle();  // 0x406500
	void RightFlipperBattle(); // 0x406528

	void Rule_405d80(MessageCode code, TPinballComponent*) // flpr01
	{
		if (static_cast<int>(code) != 1)
			return;
		TopLanesTurn(-1);
		MultLanesTurn(-1);
		LeftFlipperBattle();
	}

	void Rule_405da0(MessageCode code, TPinballComponent*) // flpr02
	{
		if (static_cast<int>(code) != 1)
			return;
		TopLanesTurn(1);
		MultLanesTurn(1);
		RightFlipperBattle();
	}

	// ---- Super Strength (0x405dc0 - 0x405de8) ----
	int g_441548 = 0;
	void PowerOn405eac();  // 0x405eac
	void PowerOff405e74(); // 0x405e74

	void StrengthOn() // 0x405dc0
	{
		PowerOn405eac();
		g_441548 = 1;
	}

	void StrengthOff() // 0x405dd4
	{
		PowerOff405e74();
		g_441548 = 0;
	}

	int PopMultiplier() // 0x405de8
	{
		return g_441548 ? 3 : 1;
	}

	// ---- the three powers from s_kout01: Super Strength (light_96), Super Speed (light_98), Flight (light100).
	// Each light flashes 5 s, is lit 25 s more, then the power ends (0x405e04 - 0x4061dc) ----
	int g_441560 = 0, g_441564 = 2; // Super Strength's timer and light state (0 flashing, 1 lit, 2 off)
	int g_44154c = 0;               // Super Speed on
	int g_441568 = 0, g_44156c = 2;
	int g_441550 = 0;               // Flight on
	int g_441570 = 0, g_441574 = 2;

	void StrengthLight(int, void*) // 0x405e04
	{
		if (g_441564 == 0)
		{
			g_441564 = 1;
			Msg(light_96, 27, 0.0f);
			g_441560 = timer::set(25.0f, nullptr, StrengthLight);
		}
		else if (g_441564 == 1)
		{
			g_441564 = 2;
			Msg(light_96, 28, 0.0f);
			StrengthOff();
		}
	}

	void PowerOff405e74() // 0x405e74
	{
		Msg(light_96, 28, 0.0f);
		KillTimer(g_441560);
		g_441564 = 2;
	}

	void PowerOn405eac() // 0x405eac
	{
		PowerOff405e74();
		g_441564 = 0;
		Msg(light_96, 4, 1.0f);
		KillTimer(g_441560);
		g_441560 = timer::set(5.0f, nullptr, StrengthLight);
	}

	// The kick of the pops and the slingshots: the part's +0x59 (this engine's Boost)
	void SetKick(component_tag_base& tag, float kick)
	{
		if (auto part = dynamic_cast<TCollisionComponent*>(tag.GetComponent()))
			part->Boost = kick;
	}

	void SpeedLightOn(); // 0x406074
	void SpeedLightOff(); // 0x40603c

	void SpeedOn() // 0x405ef8: the pops kick at 1,000 and the slingshots at 1,800
	{
		if (!g_44154c)
		{
			SetKick(a_bump01, 1000.0f);
			SetKick(a_bump02, 1000.0f);
			SetKick(a_bump03, 1000.0f);
			SetKick(a_rebo01, 1800.0f);
			SetKick(a_rebo02, 1800.0f);
			g_44154c = 1;
		}
		SpeedLightOn();
	}

	void SpeedOff() // 0x405f64: back to 55 and 90
	{
		if (g_44154c)
		{
			SetKick(a_bump01, 55.0f);
			SetKick(a_bump02, 55.0f);
			SetKick(a_bump03, 55.0f);
			SetKick(a_rebo01, 90.0f);
			SetKick(a_rebo02, 90.0f);
			g_44154c = 0;
		}
		SpeedLightOff();
	}

	void SpeedLight(int, void*) // 0x405fcc
	{
		if (g_44156c == 0)
		{
			g_44156c = 1;
			Msg(light_98, 27, 0.0f);
			g_441568 = timer::set(25.0f, nullptr, SpeedLight);
		}
		else if (g_44156c == 1)
		{
			g_44156c = 2;
			Msg(light_98, 28, 0.0f);
			SpeedOff();
		}
	}

	void SpeedLightOff() // 0x40603c
	{
		Msg(light_98, 28, 0.0f);
		KillTimer(g_441568);
		g_44156c = 2;
	}

	void SpeedLightOn() // 0x406074
	{
		SpeedLightOff();
		g_44156c = 0;
		Msg(light_98, 4, 1.0f);
		KillTimer(g_441568);
		g_441568 = timer::set(5.0f, nullptr, SpeedLight);
	}

	void FlightLightOn();  // 0x406190
	void FlightLightOff(); // 0x406158

	void FlightOn() // 0x4060c0
	{
		FlightLightOn();
		g_441550 = 1;
	}

	void FlightOff() // 0x4060d4
	{
		FlightLightOff();
		g_441550 = 0;
	}

	void FlightLight(int, void*) // 0x4060e8
	{
		if (g_441574 == 0)
		{
			g_441574 = 1;
			Msg(light100, 27, 0.0f);
			g_441570 = timer::set(25.0f, nullptr, FlightLight);
		}
		else if (g_441574 == 1)
		{
			g_441574 = 2;
			Msg(light100, 28, 0.0f);
			FlightOff();
		}
	}

	void FlightLightOff() // 0x406158
	{
		Msg(light100, 28, 0.0f);
		KillTimer(g_441570);
		g_441574 = 2;
	}

	void FlightLightOn() // 0x406190
	{
		FlightLightOff();
		g_441574 = 0;
		Msg(light100, 4, 1.0f);
		KillTimer(g_441570);
		g_441570 = timer::set(5.0f, nullptr, FlightLight);
	}

	void PowersOff() // 0x4061dc
	{
		StrengthOff();
		SpeedOff();
		FlightOff();
	}

	// ---- s_kout01 (0x4061f0, 0x406294): the next power, 75,000 ----
	int g_441544 = 0;
	int g_441554[3] = {3034, 3035, 3036}; // Super Strength! / Super Speed! / Flight!
	int g_441a44 = 0;
	int g_441578 = 0;

	void NextPower() // 0x4061f0
	{
		if (g_441544 == 0)
		{
			StrengthOn();
			Play(wave33);
		}
		else if (g_441544 == 1)
		{
			SpeedOn();
			Play(wave33);
		}
		else if (g_441544 == 2)
		{
			FlightOn();
			Play(wave33);
		}
		EmitId(1, s_kout01.GetComponent(), g_441554[g_441544], 3.0f);
		g_441544 = (g_441544 + 1) % 3;
		ScoreHit(s_kout01.GetComponent(), 75000);
	}

	void Rule_406294(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			NextPower();
			SinkFlash(1.0f);
			if (g_43d088 == 6 && g_4412f8 < 3)
			{
				g_441a44 = 1;
				Mode6Hit();
				Msg(light_53, 28, 0.0f);
				Msg(light_49, 4, 0.0f);
				if (g_441578)
					FloaterRelease(g_441578);
			}
			Msg(s_kout01, 66, 1.0f);
			KillTimer(g_4412fc);
			g_4412fc = timer::set(2.0f, nullptr, Timer402f30);
		}
		else if (c == 1017)
		{
			g_441544 = 0;
			PowersOff();
		}
	}

	// ---- s_sink01: choosing the villain to battle (0x406364 - 0x406580) ----
	int g_44157c = 0;      // how many to choose from
	int g_449d30[6] = {};  // them (1-5 not beaten yet, else 6, the Evil Twin)
	int g_441580 = 0;      // the "Battle ...?" floater
	int g_441584 = 0;      // choosing
	int g_441588 = 0;      // the one shown
	int g_44158c = 0;      // its battle
	int g_441590 = 0;      // the choice's timer
	short g_441594[8] = {-1, 3042, 3043, 3044, 3045, 3046, 3047, -1}; // the villains' names
	int g_44121c = 0;      // a timer
	float g_441220 = 0.0f; // its time

	void SetEjectTag(int tag) // the engine's 0x4464e8
	{
		g_4464e8 = tag;
		TSink::Ft2NextEjectTag = tag;
	}

	bool BattleChoices() // 0x406364
	{
		g_44157c = 0;
		for (int i = 0; i < 5; i++)
			if (!St.Beaten[i])
				g_449d30[g_44157c++] = i + 1;
		if (g_44157c == 0)
			g_449d30[g_44157c++] = 6;
		return true;
	}

	void StartBattle(int mode); // 0x40787c
	void AcceptBattle();        // 0x406528

	void AcceptBattleTimer(int, void*) // 0x406408
	{
		AcceptBattle();
	}

	void ShowBattleChoice() // 0x406414
	{
		g_44158c = g_449d30[g_441588];
		auto name = Text(g_441594[g_44158c]);
		char text[512];
		snprintf(text, sizeof text, Text(3063).c_str(), name.c_str()); // Battle %s? ...
		FloaterRelease(g_441580);
		g_441580 = Emit(0, s_sink01.GetComponent(), text, Forever);
		g_441584 = 1;
		if (pb::IsDemo()) // 0x44b488
		{
			g_44158c = g_449d30[g_44157c ? Rand() % g_44157c : 0];
			AcceptBattle();
		}
	}

	void LeftFlipperBattle() // 0x406500: the next villain
	{
		if (!g_441584)
			return;
		g_441588 = (g_441588 + 1) % g_44157c;
		ShowBattleChoice();
	}

	void AcceptBattle() // 0x406528 (the right flipper)
	{
		if (!g_441584)
			return;
		StartBattle(g_44158c);
		g_441584 = 0;
		SetEjectTag(0);
		Msg(s_sink14, 67, 2.0f);
		KillTimer(g_441590);
	}

	void RightFlipperBattle() // 0x406528
	{
		AcceptBattle();
	}

	bool BattleOn();               // 0x40756c
	void BattleTimeUp(int, void*); // 0x40858c

	// 0x406580 - s_sink01: beats the Mad Scientist in mode 2; with no battle on and at most one ball, the choice
	// of villain (straight into the battle when only one is left)
	void Rule_406580(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (g_43d088 == 2)
			{
				EndBattle(1);
				Msg(s_sink14, 67, 2.0f);
				return;
			}
			if (!BattleOn() && Table()->MultiballCount < 2)
			{
				BattleChoices();
				if (g_44157c == 1)
				{
					StartBattle(g_449d30[0]);
					SetEjectTag(0);
					Msg(s_sink14, 67, 2.0f);
					return;
				}
				g_441588 = 0;
				g_441584 = 1;
				ShowBattleChoice();
				KillTimer(g_441590);
				g_441590 = timer::set(20.0f, nullptr, AcceptBattleTimer);
				return;
			}
			if (g_44121c)
			{
				KillTimer(g_44121c);
				g_44121c = timer::set(g_441220, nullptr, BattleTimeUp);
			}
			SinkFlash(1.0f);
			Msg(s_sink14, 67, 2.0f);
		}
		else if (c == 1017)
		{
			g_441584 = 0;
			KillTimer(g_441590);
		}
	}

	// 0x4066c0 - s_kout04 / s_kout03 / s_kout05 (Slime Man's kickouts): they hold the ball (+0x140 = 4); with
	// every ball held the plunger gets a new one
	void Rule_4066c0(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			auto ball = CollisionBall();
			if (ball)
				ball->Ft2Tag = 4;
			if (g_4415b0 < 3)
				g_449d48[g_4415b0] = ball;
			g_4415b0++;
			Play(wave69);
			if (Table()->MultiballCount <= g_4415b0)
				Msg(plunger, 1019, 0.0f); // FT2 1019: relaunch
		}
		else if (c == 1017)
		{
			Msg(s_kout04, 78, 0.0f);
			Msg(s_kout03, 78, 0.0f);
			Msg(s_kout05, 78, 0.0f);
		}
	}

	// ---- Slime Man's patches (0x40676c, 0x406844): every 10 s the next slime patch grows and opens a kickout ----
	int g_4415a4 = 0, g_4415a8 = 0; // the timers
	int g_4415ac = 0;               // the next patch
	component_tag_base* g_4415b4[3] = {&slime_patch1, &slime_patch2, &slime_patch3};
	component_tag_base* g_4415c0[3] = {&s_kout04, &s_kout03, &s_kout05};
	component_tag<TLight>* g_4415cc[3] = {&light_72, &light103, &light101};
	int g_4415d8[3] = {1, 2, 1};
	int g_4415e4[3] = {6, 11, 6};

	void SlimePatchDone(int, void*);

	void SlimeNext(int, void*) // 0x40676c
	{
		KillTimer(g_4415a4);
		if (g_4415ac > 2)
			return;
		g_4415a4 = timer::set(10.0f, nullptr, SlimeNext);
		SeqRun(Seq441930, 0);
		SeqOff(Seq441948);
		AnimMsg(*g_4415b4[g_4415ac], 119, static_cast<float>(g_4415e4[g_4415ac]));
		AnimMsg(*g_4415b4[g_4415ac], 115, 0.0f);
		KillTimer(g_4415a8);
		g_4415a8 = timer::set(static_cast<float>(g_4415d8[g_4415ac]), nullptr, SlimePatchDone);
	}

	void SlimePatchDone(int, void*) // 0x406844
	{
		KillTimer(g_4415a8);
		AnimMsg(*g_4415b4[g_4415ac], 119, -1.0f);
		AnimMsg(*g_4415b4[g_4415ac], 117, -1.0f);
		Msg(*g_4415cc[g_4415ac], 17, 1.0f);
		Msg(*g_4415c0[g_4415ac], 77, 0.0f);
		g_4415ac++;
	}

	void SpinnerCount(); // 0x407798

	void Rule_4068e4(MessageCode code, TPinballComponent* caller) // spinner01: FT2 75, a turn
	{
		if (static_cast<int>(code) != 75)
			return;
		ScoreHit(caller, 750);
		SpinnerCount();
		Play(wave38);
	}

	// ---- mode 6, the Evil Twin: Krypton-@ in the kickouts s_kout06..10 (0x406954 - 0x406d08) ----
	int g_4415f0 = 0;      // a timer
	int g_4415f4[5] = {};  // the "Krypton-@" floaters
	int g_449d54[5] = {};  // the Krypton still there
	component_tag_base* KryptonKickouts[5] = {&s_kout06, &s_kout07, &s_kout08, &s_kout09, &s_kout10};
	component_tag<TLight>* KryptonLights[5] = {&light_73, &light_71, &light_93, &light_95, &light_94};

	void KryptonFloatersOff(int, void*) // 0x40691c: the floaters go after 2 s
	{
		KillTimer(g_4415f0);
		for (auto& floater : g_4415f4)
			FloaterRelease(floater);
	}

	void KryptonStart() // 0x406954
	{
		for (auto kickout : KryptonKickouts)
			Msg(*kickout, 77, 0.0f);
		for (int i = 0; i < 5; i++)
			Msg(*KryptonLights[i], 17, 1.0f);
		for (int i = 0; i < 5; i++)
			g_4415f4[i] = EmitId(1, KryptonLights[i]->GetComponent(), 3080, Forever); // Krypton-@
		KillTimer(g_4415f0);
		g_4415f0 = timer::set(2.0f, nullptr, KryptonFloatersOff);
		for (auto& left : g_449d54)
			left = 1;
	}

	int KryptonEnd() // 0x406b08: how many were left
	{
		for (auto kickout : KryptonKickouts)
			Msg(*kickout, 78, 0.0f);
		for (auto light : KryptonLights)
			Msg(*light, 17, 0.0f);
		for (auto& floater : g_4415f4)
			if (floater)
				FloaterRelease(floater);
		int left = 0;
		for (auto& k : g_449d54)
		{
			if (k)
				left++;
			k = 0;
		}
		return left;
	}

	// 0x406c14: one Krypton-@ blown up (the first left), 200,000
	bool KryptonBlowUp()
	{
		for (int i = 0; i < 5; i++)
			if (g_449d54[i])
			{
				Msg(*KryptonKickouts[i], 78, 0.0f);
				Msg(*KryptonLights[i], 17, 0.0f);
				g_449d54[i] = 0;
				if (g_4415f4[i])
					FloaterRelease(g_4415f4[i]);
				ScoreHit(KryptonLights[i]->GetComponent(), 200000);
				return true;
			}
		return false;
	}

	void Mode6Hit() // 0x406c14
	{
		KryptonBlowUp();
	}

	// 0x406d08 - s_kout06..10: 50,000 at its light, out after 0.1 s; the ball is marked (+0x140 = 6)
	void Rule_406d08(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			for (int i = 0; i < 5; i++)
				if (caller && KryptonKickouts[i]->GetComponent() == caller)
				{
					ScoreHit(KryptonLights[i]->GetComponent(), 50000);
					Msg(*KryptonKickouts[i], 66, 0.1f);
					break;
				}
			if (auto ball = CollisionBall())
				ball->Ft2Tag = 6;
		}
		else if (c == 1017)
			KryptonEnd();
	}

	// ---- the end of a ball (0x406e88, 0x406f58) and the drain (0x4070bc) ----
	int g_441224 = 0; // battles this ball
	int g_441228 = 0; // villains captured this ball
	int g_441608 = 0; // a floater
	int Music[8] = {1, 2, 3, 4, 5, 6, 7, 8}; // 0x4411fc - 0x441218: tabf1..8

	void PlayMusic(int track) // 0x40c928
	{
		midi::play_ft2_track(track);
	}

	void ShowBallCount(int left) // 0x42a294 (pbctrl.cpp): balls left, "Ball n" in box 1; the game is over after
	                             // the last player's last ball
	{
		auto t = Table();
		t->ChangeBallCount(left);
		if (left < 1)
			Box(1, "", Forever);
		else
			Box(1, Format(2042, t->MaxBallCount + 1 - left), Forever); // Ball %ld
		if (t->CurrentPlayer + 1 == t->PlayerCount && t->BallCount == 0)
		{
			t->Message(MessageCode::GameOver, 0.0f);
			if (pb::InfoTextBox)
				pb::InfoTextBox->Display(pb::get_rc_string(Msg::STRING135), -1.0);
			pb::chk_highscore();
		}
	}

	void RestorePlayer(PlayerState& state); // 0x401550
	void JackpotBox();                       // 0x40758c
	void SuperJackpotBox();                  // 0x4075d4

	// 0x40199c: the player block of `from` saved, `to`'s back (each part's own per-player fields are swapped by
	// the table, as in this engine)
	void SwitchPlayer(int from, int to)
	{
		Saved[from] = St;
		St = Saved[to];
		RestorePlayer(St);
	}

	// 0x406e88: a ball less; the next player (the jackpots stay with the table). False when the game is over.
	bool NextBall()
	{
		auto t = Table();
		ShowBallCount(t->BallCount - 1);
		BoxClear(8);
		if (t->CurrentPlayer + 1 == t->PlayerCount && t->BallCount == 0)
		{
			PlayMusic(Music[7]);
			return false;
		}
		auto jackpot = t->JackpotScore;
		auto super = SuperJackpot;
		g_43d07c = 0;
		auto from = t->CurrentPlayer;
		t->Message(MessageCode::SwitchToNextPlayer, 0.0f); // FT2 1023
		SwitchPlayer(from, t->CurrentPlayer);
		t->JackpotScore = jackpot;
		SuperJackpot = super;
		JackpotBox();
		SuperJackpotBox();
		g_43d080 = 0;
		return true;
	}

	int Intact(); // 0x408b08

	// 0x406f58: the bonus - 50,000 a building standing, 100,000 a battle, 250,000 a capture, times the multiplier
	void Bonus()
	{
		auto t = Table();
		auto total = Intact() * 50000 + g_441224 * 100000 + g_441228 * 250000;
		St.s44 = 0;
		ScoreHit(nullptr, total);
		auto m = Multiplier;
		char text[512];
		snprintf(text, sizeof text, Text(3050).c_str(), // Battles / Captures / Buildings / Total Bonus / Player n
		         static_cast<long>(g_441224 * m * 100000), static_cast<long>(g_441228 * m * 250000),
		         static_cast<long>(Intact() * m * 50000), static_cast<long>(m * total),
		         static_cast<long>(t->CurrentPlayer + 1), static_cast<long>(t->CurScore));
		Emit(0, drain.GetComponent(), text, 3.0f);
		g_441224 = 0;
		g_441228 = 0;
		St.s44 = total;
	}

	void Plunger(int ft2Code, float value)
	{
		Msg(plunger, ft2Code, value);
	}

	// 0x4070bc - the drain: tilted, the ball counts down; a held henchman / lock ball comes back; the extra ball;
	// the bonus and the next ball
	void Rule_4070bc(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		auto t = Table();
		Msg(light_54, 4, 0.0f);
		if (c == 76)
		{
			if (t->TiltLockFlag) // +0x181
			{
				Light92Off();
				if (t->MultiballCount > 0)
					return;
				if (g_43d088 == 0)
					Play(wave76);
				if (NextBall())
					Plunger(1017, 0.96f);
			}
			else if (Light92Up()) // the ball save
				Plunger(1019, 0.0f);
			else if (LockLit())
			{
				t->MultiballCount++;
				Msg(s_sink30, 67, 0.5f);
			}
			else if (t->MultiballCount == 0)
			{
				Bonus();
				if (t->ExtraBalls) // +0x15d
				{
					t->ExtraBalls--;
					EndBattle(0);
					auto jackpot = t->JackpotScore;
					auto super = SuperJackpot;
					SwitchPlayer(t->CurrentPlayer, t->CurrentPlayer);
					t->JackpotScore = jackpot;
					SuperJackpot = super;
					JackpotBox();
					SuperJackpotBox();
					Plunger(1017, 0.96f);
					Light92On(10);
					Box(8, Text(3048), Forever); // EXTRA BALL
				}
				else
				{
					if (g_43d088 == 0)
						Play(wave76);
					EndBattle(0);
					if (NextBall())
						Plunger(1017, 0.96f);
				}
			}
			else if (g_43d088 == 4)
			{
				EndBattle(0);
				if (t->MultiballCount > 0)
					return;
				Bonus();
				if (NextBall())
					Plunger(1017, 0.96f);
			}
			t->Message(MessageCode::ClearTiltLock, 0.0f); // FT2 1012
		}
		else if (c == 1017)
			FloaterRelease(g_441608);
	}

	// ---- the table's messages (0x407320) ----
	component_tag<TLight>* g_441128[51] = {}; // the lights put back after a tilt (filled at link time, 0x441128)
	int AllRuleCount();                         // the 133 rule entries (0x4403a0)
	void RuleBroadcast(int code);
	void Shuffle18();

	void NewGameState() // 0x401928
	{
		for (auto& saved : Saved)
			saved = PlayerState{};
		St = PlayerState{};
		g_43d07c = 0;
		g_43d080 = 0;
		RestorePlayer(St);
		// the parts' per-player fields are cleared by the table's reset (engine 0x42267c)
	}

	void JackpotsStart(); // 0x40761c

	void TableRules(int code)
	{
		switch (code)
		{
		case 1017: // a new ball: every rule hears it, the battle ends
			RuleBroadcast(1017);
			EndBattle(0);
			break;
		case 1011: // tilt
			if (g_441584)
			{
				g_441584 = 0;
				Msg(s_sink14, 67, 2.0f);
			}
			EmitId(0, light_98.GetComponent(), 3081, 2.0f); // TILT!!!
			DiverterLaunch();
			for (auto light : g_441128)
				if (light)
					Msg(*light, 28, 0.0f);
			if (g_43d088)
				EndBattle(0);
			FloaterRelease(g_44125c);
			Msg(light_59, 17, 0.0f);
			break;
		case 1015: // the table starts: its music
			NewGameState();
			break;
		case 1014: // a new game
			NewGameState();
			JackpotsStart();
			g_441464 = 0;
			Shuffle18();
			break;
		default:
			break;
		}
	}

	// 0x4074ef: the good deeds in a random order
	void Shuffle18()
	{
		int used[18] = {};
		for (auto& deed : g_441470)
			deed = 0;
		for (int i = 0; i < 18; i++)
		{
			int pick = Rand() % 18;
			if (used[pick])
			{
				pick = 0;
				while (pick < 18 && used[pick])
					pick++;
			}
			g_441470[i] = pick;
			used[pick] = 1;
		}
	}

	bool BattleOn() // 0x40756c: a battle (not 0, not 7)
	{
		return g_43d088 != 0 && g_43d088 != 7;
	}

	void JackpotBox() // 0x40758c
	{
		Box(3, Format(2041, Table()->JackpotScore), Forever);
	}

	void SuperJackpotBox() // 0x4075d4
	{
		Box(4, Format(3082, SuperJackpot), Forever);
	}

	void JackpotsStart() // 0x40761c: 500,000 and 1,000,000
	{
		Table()->JackpotScore = 500000;
		JackpotBox();
		SuperJackpot = 1000000;
		SuperJackpotBox();
	}

	void Rule_40764c(int* value, int add, int times, int max) // 0x40764c: add * times * the multiplier, capped
	{
		*value += add * times * Multiplier;
		if (*value > max)
			*value = max;
	}

	void Rule_40758c()
	{
		JackpotBox();
	}

	// 0x407678 / 0x4076d8 / 0x407738: the jackpot up 2,000 / 5,000 / 10,000; during a battle the Super Jackpot
	// 20,000 / 30,000 / 40,000 times its multiplier
	void JackpotUp(int jackpot, int super)
	{
		Rule_40764c(&Table()->JackpotScore, jackpot, 1, 5000000);
		JackpotBox();
		if (BattleOn())
		{
			Rule_40764c(&SuperJackpot, super, g_44160c, 20000000);
			SuperJackpotBox();
		}
	}

	void ModeHit() // 0x407678
	{
		JackpotUp(2000, 20000);
	}

	void TargetHit() // 0x4076d8
	{
		JackpotUp(5000, 30000);
	}

	void SinkEntered() // 0x407738
	{
		JackpotUp(10000, 40000);
	}

	void SpinnerCount() // 0x407798: the Super Jackpot 25,000 times its multiplier
	{
		Rule_40764c(&SuperJackpot, 25000, g_44160c, 20000000);
		SuperJackpotBox();
	}

	void SuperJackpotCapture() // 0x4077c8: 250,000 times its multiplier
	{
		Rule_40764c(&SuperJackpot, 250000, g_44160c, 20000000);
		SuperJackpotBox();
	}

	void AllDropsReset() // 0x4077f8
	{
		Drops11Up();
		Drops21Up();
		HiddenTargetsDown();
	}

	// 0x40780c: the battle's time left in box 14, every second
	int g_441a40 = 0;

	void BattleClock(int, void*)
	{
		KillTimer(g_441a40);
		if (g_44121c)
		{
			auto left = static_cast<int>(std::lround(timer::time_left(g_44121c) / 1000.0));
			ft2_boxes::Show(14, std::to_string(left).c_str(), Forever); // 0x409f08: a number
			g_441a40 = timer::set(1.0f, nullptr, BattleClock);
		}
		else
		{
			BoxClear(14);
			g_441a40 = 0;
		}
	}

	// ---- the battles (0x40787c start_battle, 0x407e08 end_battle) ----
	int g_441610 = 0; // the Quake lights' timer

	void QuakeLightsRun(int, void*) // 0x4085b4
	{
		SeqShow(Seq441698, 0);
		SeqRun(Seq441698, 1);
		KillTimer(g_441610);
	}

	void QuakeLightsBack(int, void*) // 0x4085ec
	{
		SeqRun(Seq4416b0, 2);
		SeqRun(Seq4416c8, 2);
		KillTimer(g_441610);
	}

	void Mode6Reset() // 0x408624
	{
		g_441a44 = 0;
		g_4412f8 = 0;
	}

	void BattleTimeUp(int, void*) // 0x40858c
	{
		EndBattle(0);
	}

	void StartBattle(int mode)
	{
		if (mode)
			ftlog::Line("Captain Hero rules: battle " + std::to_string(mode) + " starts");
		bool battle = mode >= 1 && mode <= 6;
		bool timed = false;
		float seconds = 0.0f;
		g_43d088 = mode;
		switch (mode)
		{
		case 0:
			PlayMusic(Music[0]);
			Msg(light_54, 4, 0.0f);
			break;
		case 1: // Quake
			PlayMusic(Music[1]);
			Play(wave44);
			AllDropsReset();
			QuakeReset();
			for (int i = 0; i < 9; i++)
				if (St.QuakeHit[i])
				{
					Msg(*g_44135c[i], 55, 0.0f);
					Msg(*g_4413a4[i], 17, 0.0f);
					g_44132c[i] = 1;
					g_441328++;
				}
			QuakeSwapStart();
			SinkFlash(1.0f);
			timed = true;
			seconds = 60.0f;
			SeqShow(Seq4416b0, 0);
			SeqShow(Seq4416c8, 0);
			SeqRun(Seq4416b0, 1);
			SeqRun(Seq4416c8, 1);
			KillTimer(g_441610);
			g_441610 = timer::set(1.5f, nullptr, QuakeLightsRun);
			FloaterRelease(g_449d24);
			g_449d24 = Emit(1, a_spot11.GetComponent(), Format(3068, 9 - g_441328), Forever);
			break;
		case 2: // Mad Scientist
			PlayMusic(Music[2]);
			Play(wave53);
			AllDropsReset();
			Drops29Up();
			timed = true;
			seconds = 60.0f;
			SeqRun(Seq44175c, 1);
			break;
		case 3: // Mystman
			PlayMusic(Music[3]);
			Play(wave61);
			AllDropsReset();
			HenchmenStart();
			timed = true;
			seconds = 60.0f;
			break;
		case 4: // Slime Man
			PlayMusic(Music[4]);
			Play(wave71);
			AllDropsReset();
			timed = true;
			seconds = 60.0f;
			SeqRun(Seq441978, 1);
			FloaterRelease(g_441274);
			g_441274 = Emit(1, a_bump01.GetComponent(), Format(3074, 8 - St.BumpHits), Forever);
			KillTimer(g_4415a4);
			g_4415a4 = timer::set(10.0f, nullptr, SlimeNext);
			g_4415ac = 0;
			break;
		case 5: // Mr. Pling: a ball from s_sink13 marked for him
			PlayMusic(Music[5]);
			Play(wave79);
			AllDropsReset();
			timed = true;
			seconds = 60.0f;
			SetEjectTag(5);
			Msg(s_sink13, 67, 0.0f);
			Table()->MultiballCount++;
			break;
		case 6: // the Evil Twin
			PlayMusic(Music[6]);
			Play(wave85);
			AllDropsReset();
			Mode6Reset();
			KryptonStart();
			if (g_441578)
				FloaterRelease(g_441578);
			g_441578 = EmitId(1, a_drop21.GetComponent(), 3079, Forever); // Blow Up Krypton-@
			Msg(light_53, 4, 0.0f);
			SeqFirst(Seq4419c8);
			break;
		case 7:
			PlayMusic(Music[7]);
			break;
		default:
			break;
		}
		FloaterRelease(g_441580);
		if (battle)
		{
			g_441224++;
			MysteryLight();
			ScoreHit(s_sink01.GetComponent(), 100000);
			Msg(light_54, 28, 0.0f);
			if (mode != 2 && mode != 6)
				g_441580 = EmitId(1, s_sink01.GetComponent(), 3033, Forever); // [ Extend Battle
		}
		else
			g_441580 = EmitId(1, s_sink01.GetComponent(), 3041, Forever); // [ Battle Villain
		if (timed)
		{
			KillTimer(g_44121c);
			g_44121c = timer::set(seconds, nullptr, BattleTimeUp);
			g_441220 = seconds;
			g_441a40 = timer::set(0.1f, nullptr, BattleClock);
		}
		else
			g_441220 = 0.0f;
	}

	void HeroLights402z(PlayerState& state); // 0x401850
	bool EvilTwinBeaten();                   // 0x408784
	void ClearState(PlayerState& state);     // 0x4014c4

	void EndBattle(int success)
	{
		auto mode = g_43d088;
		if (mode)
			ftlog::Line("Captain Hero rules: battle " + std::to_string(mode) + (success ? " won" : " over"));
		bool battle = mode >= 1 && mode <= 6;
		switch (mode)
		{
		case 1:
		{
			FloaterRelease(g_449d24);
			for (int i = 0; i < 9; i++)
				St.QuakeHit[i] = g_44132c[i];
			QuakeReset();
			SeqStop(Seq441698);
			SeqStop(Seq4416b0);
			SeqStop(Seq4416c8);
			KillTimer(g_441610);
			static component_tag<TLight>* bars[9] = {&quake_bar01, &quake_bar02, &quake_bar03, &quake_bar04,
			                                        &quake_bar05, &quake_bar06, &quake_bar07, &quake_bar08,
			                                        &quake_bar09};
			if (success)
			{
				for (auto bar : bars)
					Msg(*bar, 17, 1.0f);
				SeqRun(Seq4416b0, 2);
				SeqRun(Seq4416c8, 2);
				St.Beaten[0] = 1;
				Play(wave45);
			}
			else
			{
				for (auto bar : bars)
					Msg(*bar, 17, 0.0f);
				SeqRun(Seq441698, 2);
				g_441610 = timer::set(2.0f, nullptr, QuakeLightsBack);
				St.Beaten[0] = 0;
				Play(wave46);
			}
			break;
		}
		case 2:
			Drops29Down();
			SeqRun(Seq44175c, 2);
			SeqOff(Seq441744);
			if (success)
			{
				SeqShow(Seq44172c, 0);
				St.Beaten[1] = 1;
				Play(wave54);
			}
			else
			{
				St.Beaten[1] = 0;
				Play(wave55);
			}
			break;
		case 3:
			FloaterRelease(g_441278);
			HenchmenOff();
			if (success)
			{
				St.Beaten[2] = 1;
				St.HenchmanHits = 0;
				Play(wave62);
			}
			else
			{
				St.Beaten[2] = 0;
				Play(wave63);
			}
			HeroLights402z(St);
			break;
		case 4:
			FloaterRelease(g_441274);
			g_4415b0 = 0;
			Msg(s_kout04, 78, 0.0f);
			Msg(s_kout03, 78, 0.0f);
			Msg(s_kout05, 78, 0.0f);
			KillTimer(g_4415a4);
			KillTimer(g_4415a8);
			for (auto patch : g_4415b4)
			{
				AnimMsg(*patch, 119, -1.0f);
				AnimMsg(*patch, 117, -1.0f);
			}
			Msg(light_72, 17, 0.0f);
			Msg(light103, 17, 0.0f);
			Msg(light101, 17, 0.0f);
			if (success)
			{
				Play(wave70);
				Msg(s_kout04, 66, 0.0f);
				Msg(s_kout03, 66, 0.0f);
				Msg(s_kout05, 66, 0.0f);
				St.Beaten[3] = 1;
				St.BumpHits = 0;
				SeqFirst(Seq441960);
				SeqOff(Seq441930);
				SeqOff(Seq441948);
				SeqOff(Seq441978);
				Play(wave72);
			}
			else
			{
				for (auto& held : g_449d48)
					if (held)
					{
						BallDisable(held);
						held = nullptr;
						Table()->MultiballCount--;
					}
				St.Beaten[3] = 0;
				SeqRun(Seq441978, 2);
				SeqOff(Seq441930);
				SeqOff(Seq441948);
				Play(wave73);
			}
			for (auto& held : g_449d48)
				held = nullptr;
			break;
		case 5:
			FloaterRelease(g_44153c);
			Activate(a_rebo03, false);
			Activate(a_rebo05, false);
			Activate(a_rebo04, false);
			SeqOff(Seq4419ac);
			if (success)
			{
				St.Beaten[4] = 1;
				St.PlingHits = 0;
				Msg(light_pl, 17, 1.0f);
				Play(wave80);
			}
			else
			{
				St.Beaten[4] = 0;
				Play(wave81);
			}
			break;
		case 6:
			if (g_441578)
				FloaterRelease(g_441578);
			Msg(light_53, 28, 0.0f);
			Msg(light_49, 28, 0.0f);
			SeqOff(Seq4419c8);
			if (EvilTwinBeaten())
				success = 1;
			if (success) // all the villains again
			{
				ClearState(St);
				RestorePlayer(St);
			}
			else
				Play(wave87);
			KryptonEnd();
			Mode6Reset();
			success = 0; // the Super Jackpot was the prize
			break;
		default:
			break;
		}
		if (battle)
		{
			MysteryOff();
			if (success)
			{
				g_441228++;
				SuperJackpotCapture();
				ScoreHit(flpr02.GetComponent(), Table()->JackpotScore);
				EmitId(1, light_92.GetComponent(), 3064, 3.0f); // JACKPOT!!!
				Table()->JackpotScore = 500000;
				JackpotBox();
			}
		}
		if (g_44121c)
		{
			KillTimer(g_44121c);
			g_441220 = 0.0f;
		}
		StartBattle(0);
	}

	void ShakeTable(float seconds); // engine 0x40b9e4

	void SinkFlash(float seconds) // 0x40859c: in Quake the table shakes
	{
		if (g_43d088 == 1)
			ShakeTable(seconds);
	}

	// 0x408638 - mode 6: three hits on the Evil Twin (s_kout01 / downtown_ramp) win the Super Jackpot: all three
	// powers, four balls out, the lock for 5 s
	void Mode6Ramp()
	{
		if (g_441a44 != 1)
			return;
		if (++g_4412f8 >= 3)
		{
			SeqOff(Seq4419c8);
			Play(wave86);
			g_441a44 = 2;
			NextPower();
			NextPower();
			NextPower();
			Msg(s_sink03, 67, 1.0f);
			Msg(s_sink05, 67, 1.0f);
			Msg(s_sink04, 67, 1.0f);
			Msg(s_sink01, 67, 1.0f);
			Table()->MultiballCount += 4;
			LockOn(5);
			Msg(light_49, 28, 0.0f);
			ScoreHit(flpr02.GetComponent(), SuperJackpot);
			EmitId(1, light_92.GetComponent(), 3065, 3.0f); // SUPER JACKPOT!!!
			SuperJackpot = 1000000;
			SuperJackpotBox();
			FloaterRelease(g_441580);
		}
		else if (g_4412f8 == 1)
			Play(wave88);
	}

	bool EvilTwinBeaten() // 0x408784
	{
		return g_441a44 == 2;
	}

	// ---- the city's buildings (0x408798 - 0x408b28): 0 standing, 1 damaged, 2 down ----
	LightSeq& BuildingSeq(int i) // 0x408798
	{
		return Buildings[std::max(0, std::min(i, 9))];
	}

	void BuildingShow(PlayerState& state, int i) // 0x40160c
	{
		SeqShow(BuildingSeq(i), state.Building[i]);
	}

	void RepairAll() // 0x408838
	{
		bool any = false;
		for (int i = 0; i < 10; i++)
			if (St.Building[i])
			{
				any = true;
				St.Building[i] = 0;
				BuildingShow(St, i);
			}
		if (any)
			Play(wave03);
		g_44126c = 0;
	}

	void RepairOne() // 0x40888c: a random damaged building repaired
	{
		int damaged[10], count = 0;
		for (int i = 0; i < 10; i++)
			if (St.Building[i])
				damaged[count++] = i;
		if (count <= 0)
			return;
		auto which = damaged[Rand() % count];
		St.Building[which] = 0;
		BuildingShow(St, which);
		Play(wave03);
		if (count - 1 <= 0)
			g_44126c = 0;
	}

	void Repair(int buildings) // 0x408940
	{
		for (int i = 0; i < buildings; i++)
			RepairOne();
	}

	void ShowRepairText()
	{
		g_44126c = 1;
		FloaterRelease(g_441270);
		g_441270 = EmitId(1, a_bump03.GetComponent(), 3001, Forever); // Hit Bumpers to Repair Buildings
	}

	void Damage(int i) // 0x40895c
	{
		if (St.Building[i] < 2)
		{
			St.Building[i]++;
			BuildingShow(St, i);
			Play(St.Building[i] == 1 ? wave47 : wave48);
		}
		ShowRepairText();
	}

	void Destroy(int i) // 0x408a1c
	{
		if (St.Building[i] < 2)
		{
			St.Building[i] = 2;
			BuildingShow(St, i);
			Play(wave48);
		}
		ShowRepairText();
	}

	// 0x408ac8: a thrown ball (+0x140 set) hits building i: the Evil Twin's balls (6) bring it down, others damage it
	void BuildingHit(int i)
	{
		auto ball = CollisionBall();
		if (!ball || !ball->Ft2Tag)
			return;
		if (i != -1)
		{
			if (ball->Ft2Tag == 6)
				Destroy(i);
			else
				Damage(i);
		}
		ball->Ft2Tag = 0;
	}

	int Intact() // 0x408b08
	{
		int standing = 0;
		for (auto b : St.Building)
			if (b != 2)
				standing++;
		return standing;
	}

	// 0x408b28 - btrig01..10: the building triggers
	void Rule_408b28(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		static component_tag_base* triggers[10] = {&btrig01, &btrig02, &btrig03, &btrig04, &btrig05,
		                                          &btrig06, &btrig07, &btrig08, &btrig09, &btrig10};
		for (int i = 0; i < 10; i++)
			if (caller == triggers[i]->GetComponent())
			{
				BuildingHit(i);
				return;
			}
	}

	// ---- keys (0x408bf8 - 0x408ccc) ----
	int g_441bb0 = 0, g_441bb4 = 0, g_441bc8 = 0;
	int g_441bb8[3] = {3037, 3038, 3039}; // Careful... / Watch Out... / Uh-oh...

	void TauntOff(int, void*) // 0x408bf8
	{
		KillTimer(g_441bb4);
		FloaterRelease(g_441bc8);
	}

	void TauntKey(int key) // 0x408c20: 0x5f (a nudge too hard) the next warning for 5 s, 0x60 (tilt) "Holy cow..."
	{
		if (key == 0x5f)
		{
			FloaterRelease(g_441bc8);
			g_441bc8 = EmitId(0, light_69.GetComponent(), g_441bb8[g_441bb0], Forever);
			g_441bb0 = (g_441bb0 + 1) % 3;
			KillTimer(g_441bb4);
			g_441bb4 = timer::set(5.0f, nullptr, TauntOff);
		}
		if (key == 0x60)
		{
			FloaterRelease(g_441bc8);
			EmitId(0, light_69.GetComponent(), 3040, 3.0f);
		}
	}

	void HeroCheatKey(int key) // 0x408ccc: '0'-'6' start that battle
	{
		if (key < '0' || key > '9')
			return;
		auto n = key - '0';
		if (g_43d088)
			EndBattle(0);
		if (n <= 6)
			StartBattle(n);
	}

	// ---- 0x408d70 / 0x408dec / 0x408e60 ----
	// 0x408d70: an active ball over the part's box (grown by the ball's size)
	bool BallOver(TBall* ball, TPinballComponent* part)
	{
		auto solid = dynamic_cast<TCollisionComponent*>(part);
		if (!ball || !solid || !ball->ActiveFlag)
			return false;
		auto grow = Table()->CollisionCompOffset * 0.5f; // table +0x121 times 0.5 (0x408de8)
		auto& box = solid->AABB; // +0x35
		return ball->Position.X >= box.XMin - grow && ball->Position.Y >= box.YMin - grow &&
			ball->Position.X <= box.XMax + grow && ball->Position.Y <= box.YMax + grow;
	}

	bool HenchmanFree(TPinballComponent* bumper) // 0x408dec: no ball over the bumper
	{
		for (auto ball : Table()->BallList)
			if (BallOver(ball, bumper))
				return false;
		return true;
	}

	void HeroLights402z(PlayerState& state) // 0x401850: Mystman beaten
	{
		Msg(hero03Za, 17, state.Beaten[2] ? 1.0f : 0.0f);
		Msg(hero03Zb, 17, state.Beaten[2] ? 1.0f : 0.0f);
	}

	// ---- the player block's restore (0x4014c4 - 0x401920) ----
	void ClearState(PlayerState& state) // 0x4014c4
	{
		state.Diverter = 0;
		for (auto& b : state.Building)
			b = 0;
		for (auto& v : state.Beaten)
			v = 0;
		state.s40 = 0;
		state.BumpHits = 0;
		state.HenchmanHits = 0;
		state.PlingHits = 0;
		for (auto& d : state.Drop29Hit)
			d = 0;
		for (auto& q : state.QuakeHit)
			q = 0;
		state.s44 = 0;
		g_43d07c = 0;
		g_43d080 = 0;
	}

	void SlingLights() // 0x40159c
	{
		SeqShow(Seq441a10, g_4411f4);
		SeqShow(Seq441a28, g_4411f8);
	}

	void QuakeLights(PlayerState& state) // 0x401650
	{
		KillTimer(g_441610);
		SeqShow(Seq4416b0, 0);
		SeqShow(Seq4416c8, 0);
		static component_tag<TLight>* bars[9] = {&quake_bar01, &quake_bar02, &quake_bar03, &quake_bar04,
		                                        &quake_bar05, &quake_bar06, &quake_bar07, &quake_bar08,
		                                        &quake_bar09};
		for (auto bar : bars)
			Msg(*bar, 17, state.Beaten[0] ? 1.0f : 0.0f);
		if (state.Beaten[0])
			SeqShow(Seq441698, 14);
		else
			SeqOff(Seq441698);
	}

	void RestorePlayer(PlayerState& state) // 0x401550
	{
		SlingLights();
		Diverters(state);
		for (int i = 0; i < 10; i++) // 0x401630
			BuildingShow(state, i);
		QuakeLights(state);
		if (state.Beaten[1]) // 0x401824
			SeqShow(Seq44172c, 0);
		else
			SeqOff(Seq44172c);
		HeroLights402z(state);
		Msg(hero04z, 17, state.Beaten[3] ? 1.0f : 0.0f); // 0x4018b0
		Msg(light_pl, 17, state.Beaten[4] ? 1.0f : 0.0f); // 0x4018e8
		// 0x401920: nothing
	}

	// ---- the table shakes (engine 0x40b9e4 / 0x40ba28 / 0x40ba94): the picture moves a pixel and back every
	// frame for `seconds` ----
	int ShakeTimer = 0, ShakeStepTimer = 0, ShakeStep = 0;

	void ShakeStepTick(int, void*)
	{
		ShakeStepTimer = 0;
		if (!ShakeTimer)
			return;
		render::shift((ShakeStep & 1) ? -1 : 1, 0);
		ShakeStep++;
		ShakeStepTimer = timer::set(0.02f, nullptr, ShakeStepTick);
	}

	void ShakeEnd(int, void*)
	{
		ShakeTimer = 0;
		KillTimer(ShakeStepTimer);
		if (ShakeStep & 1)
			render::shift(-1, 0);
		ShakeStep = 0;
	}

	void ShakeTable(float seconds)
	{
		if (ShakeTimer)
			timer::kill(ShakeTimer);
		else
			ShakeStepTimer = timer::set(0.02f, nullptr, ShakeStepTick);
		ShakeTimer = timer::set(seconds, nullptr, ShakeEnd);
	}

	// 0x408e60 - in the demo, a ball that stopped away from the flippers and the plunger is nudged; after 20 tries it
	// goes and the plunger serves another
	void DemoRescue(TBall* ball, int tries)
	{
		if (!pb::IsDemo() || !ball)
			return;
		for (auto part : {&flpr01, &flpr03, &flpr04, &flpr02})
			if (BallOver(ball, part->GetComponent()))
				return;
		if (BallOver(ball, plunger.GetComponent()))
			return;
		if (tries > 20)
		{
			BallDisable(ball);
			Table()->MultiballCount--;
			Plunger(1019, 0.0f);
			return;
		}
		vector3 up{0.0f, -1.0f, 0.0f}; // 0x441bcc
		ball->throw_ball(&up, 90.0f, 1.0f, 0.0f);
	}

	// ---- the rule table (0x4403a0): 133 parts and their rules ----
	using RuleFn = void (*)(MessageCode, TPinballComponent*);

	struct RuleEntry
	{
		component_tag_base* Tag;
		RuleFn Fn;
	};

	RuleEntry Rules[] = {
		{&plunger, Rule_4020d8}, {&a_bump01, Rule_4023c8}, {&a_bump02, Rule_4023c8}, {&a_bump03, Rule_4023c8},
		{&a_bump04, Rule_402668}, {&a_bump05, Rule_402668}, {&a_bump07, Rule_402668}, {&a_bump06, Rule_402668},
		{&a_rebo01, Rule_402a74}, {&a_rebo02, Rule_402a74}, {&a_rebo03, Rule_405944}, {&a_rebo05, Rule_405944},
		{&a_rebo04, Rule_405944}, {&a_drop12, Rule_402be8}, {&a_drop11, Rule_402c88}, {&a_drop21, Rule_402f50},
		{&a_drop20, Rule_402fb4}, {&a_drop19, Rule_402ff0}, {&a_drop18, Rule_40300c}, {&a_spot19, Rule_403158},
		{&a_spot18, Rule_40319c}, {&a_spot20, Rule_4031d0}, {&a_spot06, Rule_403290}, {&a_spot07, Rule_4032e0},
		{&a_spot08, Rule_403320}, {&a_spot02, Rule_40348c}, {&a_spot03, Rule_4034b8}, {&a_spot04, Rule_4034d4},
		{&a_spot05, Rule_4034f0}, {&a_drop13, Rule_403734}, {&a_drop17, Rule_HiddenTarget<2>},
		{&a_drop15, Rule_HiddenTarget<3>}, {&a_drop16, Rule_HiddenTarget<4>}, {&a_drop14, Rule_HiddenTarget<5>},
		{&a_spot09, Rule_403820}, {&a_spot10, Rule_403820}, {&a_spot11, Rule_403820}, {&a_spot12, Rule_403820},
		{&a_spot13, Rule_403820}, {&a_spot14, Rule_403820}, {&a_spot15, Rule_403820}, {&a_spot16, Rule_403820},
		{&a_drop01, Rule_Quake<1>}, {&a_drop10, Rule_Quake<1>}, {&a_drop02, Rule_Quake<2>}, {&a_drop23, Rule_Quake<2>},
		{&a_drop03, Rule_Quake<3>}, {&a_drop22, Rule_Quake<3>}, {&a_drop04, Rule_Quake<4>}, {&a_drop24, Rule_Quake<4>},
		{&a_drop05, Rule_Quake<5>}, {&a_drop26, Rule_Quake<5>}, {&a_drop06, Rule_Quake<6>}, {&a_drop27, Rule_Quake<6>},
		{&a_drop07, Rule_Quake<7>}, {&a_drop28, Rule_Quake<7>}, {&a_drop08, Rule_Quake<8>}, {&a_drop47, Rule_Quake<8>},
		{&a_drop09, Rule_Quake<9>}, {&a_drop48, Rule_Quake<9>},
		{&a_drop29, Rule_403fa8}, {&a_drop30, Rule_403fa8}, {&a_drop31, Rule_403fa8}, {&a_drop32, Rule_403fa8},
		{&a_drop33, Rule_403fa8}, {&a_drop34, Rule_403fa8}, {&a_drop35, Rule_403fa8}, {&a_drop36, Rule_403fa8},
		{&a_drop37, Rule_403fa8}, {&a_drop38, Rule_403fa8}, {&a_drop39, Rule_403fa8}, {&a_drop40, Rule_403fa8},
		{&a_drop41, Rule_403fa8}, {&a_drop42, Rule_403fa8}, {&a_drop43, Rule_403fa8}, {&a_drop44, Rule_403fa8},
		{&a_drop45, Rule_403fa8}, {&a_drop46, Rule_403fa8},
		{&s_sink14, Rule_404258}, {&s_sink05, Rule_404344}, {&s_sink04, Rule_404470}, {&s_sink01, Rule_406580},
		{&s_sink03, Rule_404840}, {&s_sink13, Rule_4049ac}, {&s_sink07, Rule_404aac}, {&s_sink30, Rule_405018},
		{&ss_trigger, Rule_401da0}, {&s_sink08, Rule_404ad0}, {&s_sink09, Rule_404b10}, {&s_sink10, Rule_404b28},
		{&s_sink11, Rule_404bbc}, {&s_sink12, Rule_404be0}, {&s_sink15, Rule_404c04}, {&s_sink20, Rule_404c78},
		{&a_roll01, Rule_4052e0}, {&a_roll02, Rule_40536c}, {&a_roll03, Rule_4053f4}, {&a_roll04, Rule_40547c},
		{&a_roll05, Rule_40552c}, {&a_roll06, Rule_405710}, {&a_roll07, Rule_4057ec}, {&a_roll08, Rule_405898},
		{&flpr01, Rule_405d80}, {&flpr02, Rule_405da0}, {&s_kout02, Rule_4045a4}, {&s_kout01, Rule_406294},
		{&s_kout04, Rule_4066c0}, {&s_kout03, Rule_4066c0}, {&s_kout05, Rule_4066c0}, {&spinner01, Rule_4068e4},
		{&s_kout06, Rule_406d08}, {&s_kout07, Rule_406d08}, {&s_kout08, Rule_406d08}, {&s_kout09, Rule_406d08},
		{&s_kout10, Rule_406d08},
		{&btrig01, Rule_408b28}, {&btrig02, Rule_408b28}, {&btrig03, Rule_408b28}, {&btrig04, Rule_408b28},
		{&btrig05, Rule_408b28}, {&btrig06, Rule_408b28}, {&btrig07, Rule_408b28}, {&btrig08, Rule_408b28},
		{&btrig09, Rule_408b28}, {&btrig10, Rule_408b28},
		{&s_ramp02, Rule_405ac4}, {&downtown_ramp, Rule_405bf8}, {&s_elev01, Rule_401b90},
		{&capitol_extension_ramp, Rule_401b90}, {&uptown_ramp, Rule_401b90}, {&warehouse_ramp, Rule_401b90},
		{&lighthouse_ramp, Rule_401b90}, {&drain, Rule_4070bc},
	};
	static_assert(sizeof Rules / sizeof Rules[0] == 133, "the original table has 133 entries");

	std::unordered_map<TPinballComponent*, RuleFn> RuleOf;

	void RuleCall(int code, TPinballComponent* comp) // 0x401b54
	{
		auto rule = RuleOf.find(comp);
		if (rule != RuleOf.end())
			rule->second(static_cast<MessageCode>(code), comp);
	}

	void RuleBroadcast(int code) // 0x407364: every rule but the plunger's
	{
		for (auto& entry : Rules)
			if (entry.Tag != &plunger)
				entry.Fn(static_cast<MessageCode>(code), entry.Tag->GetComponent());
	}

	int AllRuleCount()
	{
		return static_cast<int>(sizeof Rules / sizeof Rules[0]);
	}

	// This engine's messages to the rules in Full Tilt 2 numbers
	int ToFt2(MessageCode code, TPinballComponent* caller)
	{
		switch (code)
		{
		case MessageCode::ControlCollision:
			return dynamic_cast<TFlagSpinner*>(caller) ? 75 : 76;
		case MessageCode::ControlBallCaptured: return 69;
		case MessageCode::ControlBallReleased: return 70;
		case MessageCode::ControlTimerExpired: return 72;
		case MessageCode::ControlNotifyTimerExpired: return 73;
		case MessageCode::Ft1BlockerArrived: return 63;
		case MessageCode::Ft1RampEnter: return 86;
		case MessageCode::Ft1RampExit2: return 87;
		case MessageCode::Ft1RampExit3: return 88;
		case MessageCode::PlungerFeedBall: return 1016;
		case MessageCode::PlungerStartFeedTimer: return 1017;
		case MessageCode::PlungerLaunchBall: return 1018;
		case MessageCode::PlungerRelaunchBall: return 1019;
		case MessageCode::PlayerChanged: return 1022;
		case MessageCode::GameOver: return 1024;
		case MessageCode::SwitchToNextPlayer: return 1023;
		case MessageCode::Reset: return 1026;
		default:
			return static_cast<int>(code);
		}
	}

	void AnimationArrived(TFT2Animation* animation) // FT2 63 from an animation to its rule
	{
		RuleCall(63, animation);
	}
}

// ---- the parts' messages to the rules (0x401b54) and the table's own (0x407320) ----

bool ft2_hero::Wanted()
{
	return !getenv("FT2_HERO_OLD"); // FT2_HERO_OLD=1: the earlier re-created rules (ft2_control.cpp) instead
}

bool ft2_hero::Link(TPinballTable* table)
{
	Clear();
	int missing = 0;
	std::string missingNames;
	for (auto tag : TagRegistry())
	{
		tag->SetComponent(nullptr);
		for (auto component : table->ComponentList)
			if (component->GroupName && tag->Name && !strcmp(component->GroupName, tag->Name))
			{
				tag->SetComponent(component);
				break;
			}
		if (!tag->GetComponent())
		{
			missing++;
			missingNames += std::string(" ") + (tag->Name ? tag->Name : "?");
		}
	}
	if (missing)
		ftlog::Line("Captain Hero rules: " + std::to_string(missing) + " parts not on the table:" + missingNames);
	for (auto& entry : Rules)
		if (auto comp = entry.Tag->GetComponent())
			RuleOf[comp] = entry.Fn;
	static component_tag<TLight>* tiltLights[51] = {
		&light_09, &light_50, &light_07, &light_46, &light_47, &light_48, &light_49, &light_51, &light_53, &light_54,
		&light_55, &light_56, &light_57, &light_58, &light_59, &light_60, &light_61, &light_62, &light_63, &light_64,
		&light_65, &light_66, &light_67, &light_74, &light_78, &light_79, &light_80, &light_81, &light_82, &light_83,
		&light_84, &light_85, &light_86, &light_87, &light_88, &light_89, &light_92, &light_96, &light_98, &light100,
		&light_a5, &light_a6, &light_a7, &light_a8, &light_68, &light_69, &light_71, &light_73, &light_93, &light_94,
		&light_95};
	for (int i = 0; i < 51; i++)
		g_441128[i] = tiltLights[i];
	TRamp::Ft1Events = true;
	TFT2Animation::Ft2Arrived = AnimationArrived;
	Active = true;
	TableRules(1015);
	return true;
}

void ft2_hero::Clear()
{
	if (!Active)
		return;
	Active = false;
	RuleOf.clear();
	TRamp::Ft1Events = false;
	TFT2Animation::Ft2Arrived = nullptr;
}

bool ft2_hero::Handle(MessageCode code, TPinballComponent* cmp)
{
	if (!Active)
		return false;
	auto c = ToFt2(code, cmp);
	RuleCall(c, cmp);
	return true;
}

bool ft2_hero::TableHandler(MessageCode code)
{
	if (!Active)
		return false;
	switch (code)
	{
	case MessageCode::Reset: // FT2 1026: the table's reset
		Multiplier = 1;
		break;
	case MessageCode::NewGame:
		TableRules(1014);
		break;
	case MessageCode::SetTiltLock:
		TableRules(1011);
		break;
	default:
		break;
	}
	return true;
}

void ft2_hero::Event(int event)
{
	if (Active && !pb::IsDemo())
		TauntKey(event);
}

void ft2_hero::CheatKey(int key)
{
	if (Active && !pb::IsDemo() && pb::cheat_mode)
		HeroCheatKey(key);
}
