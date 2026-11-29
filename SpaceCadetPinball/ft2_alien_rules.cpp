// Alien Daze rules, translated from Alien.exe alien\src\control.cpp (see ft2_alien_rules.h).
//
// Conventions as ft2_hero.cpp: each function carries its original address, data globals keep their address in
// their name (g_448a70), messages are written in Full Tilt 2 numbers through Msg() (ft2/ft1_engine.md).
// Translated so far: 0x42c418 - 0x42d3f8 (the rest follows in address order).

#include "pch.h"
#include <algorithm>
#include <unordered_map>
#include "ft2_alien_rules.h"

#include "control.h"
#include "ft_log.h"
#include "ft2_animation.h"
#include "ft2_boxes.h"
#include "ft2_control.h"
#include "ft2_floaters.h"
#include "midi.h"
#include "pb.h"
#include "score.h"
#include "table_art.h"
#include "timer.h"
#include "TBall.h"
#include "TLight.h"
#include "TPinballComponent.h"
#include "TPinballTable.h"
#include "TSink.h"
#include "TSound.h"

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

	// ---- the parts (rule table 0x442dd8 and tag list 0x4431c8) ----
#define A_TAG(type, name) component_tag<type> name{#name}; TagReg reg_##name{&name};
#include "ft2_alien_parts.inc"
#undef A_TAG

	TPinballTable* Table() { return control::TableG; } // 0x440dc4

	// ---- engine calls (as in ft2_hero.cpp) ----
	MessageCode Ft2Code(int code)
	{
		switch (code)
		{
		case 27: return MessageCode::TLightFtTmpOverrideOn;
		case 28: return MessageCode::TLightFtTmpOverrideOff;
		case 29: return MessageCode::TLightFtResetOverride;
		case 55: return MessageCode::TPopupTargetDisable;
		case 56: return MessageCode::TPopupTargetEnable;
		case 64: return MessageCode::TGateDisable;
		case 65: return MessageCode::TGateEnable;
		case 66: return MessageCode::TKickoutRestartTimer;
		case 67: return MessageCode::TSinkResetTimer;
		case 77: return MessageCode::Ft1Activate;
		case 78: return MessageCode::Ft1Deactivate;
		case 1016: return MessageCode::PlungerFeedBall;
		case 1017: return MessageCode::PlungerStartFeedTimer;
		case 1018: return MessageCode::PlungerLaunchBall;
		case 1019: return MessageCode::PlungerRelaunchBall;
		case 1023: return MessageCode::SwitchToNextPlayer;
		case 1024: return MessageCode::PlayerChanged;
		case 1026: return MessageCode::Reset;
		default:
			if (code < 30 || code >= 1000)
				return static_cast<MessageCode>(code);
			ftlog::Line("Alien Daze rules: FT2 message " + std::to_string(code) + " not mapped yet");
			return static_cast<MessageCode>(code);
		}
	}

	int Msg(TPinballComponent* comp, int code, float value)
	{
		return comp ? comp->Message(Ft2Code(code), value) : 0;
	}

	int Msg(component_tag_base& tag, int code, float value)
	{
		return Msg(tag.GetComponent(), code, value);
	}

	void Play(component_tag<TSound>& sound)
	{
		if (sound.Component)
			sound.Component->Play(nullptr, "ft2_alien_rules");
	}

	std::string Text(int id) // 0x40d074
	{
		return table_art::Text(id, "");
	}

	int Rand() { return rand() & 0x7fff; } // 0x437ce4

	void KillTimer(int& timer) // 0x4294ac
	{
		if (timer)
			timer::kill(timer);
		timer = 0;
	}

	float TimeLeft(int timer) // 0x429444
	{
		return timer::time_left(timer) / 1000.0f;
	}

	const float Forever = 1.0e9f;

	void Box(int index, const std::string& text, float seconds) // 0x401314 / 0x401434 (by text id)
	{
		ft2_boxes::Show(index, text.empty() ? nullptr : text.c_str(), seconds);
	}

	void BoxText(int index, int textId, float seconds)
	{
		Box(index, Text(textId), seconds);
	}

	void BoxNumber(int index, long number, float seconds) // 0x401480: "%ld"
	{
		Box(index, std::to_string(number), seconds);
	}

	void FloaterRelease(int& floater) // 0x402c94
	{
		ft2_floaters::Release(floater);
	}

	bool LightLit(component_tag_base& tag) // 0x42c874: on, timed or flashing (+0x2d, +0x39, +0x31)
	{
		auto light = dynamic_cast<TLight*>(tag.GetComponent());
		return light && light->light_on();
	}

	bool LightFlashing(component_tag_base& tag) // 0x42c89c (+0x31)
	{
		auto light = dynamic_cast<TLight*>(tag.GetComponent());
		return light && light->FlasherOnFlag;
	}

	void PlayMusic(int track) // 0x4033a4
	{
		midi::play_ft2_track(track);
	}

	// ---- scores (0x42c6ac - 0x42c7c8) ----
	int g_448a80 = 1;                      // the score multiplier
	TPinballComponent* g_448a68 = nullptr; // the part that scored last
	int g_448a6c = 0;                      // the next mission is chosen by the next hit
	int g_448a70 = 0;                      // a mission running
	int g_448a74 = 0, g_448a78 = 0, g_448a7c = 0; // floaters

	void RuleCall(int code, TPinballComponent* comp); // 0x42c6ac

	int AddScore(int points) // the table's 0x421d68
	{
		auto t = Table();
		if (t->JackpotScoreFlag)
			t->JackpotScore = std::min(t->JackpotScore + points, 10000000);
		if (t->BonusScoreFlag)
			t->BonusScore = std::min(t->BonusScore + points, 5000000);
		t->CurScore += points + t->ScoreAdded;
		if (t->CurScore > 1000000000)
		{
			t->CurScore -= 1000000000;
			t->CurScoreE9++;
		}
		score::set(t->CurScoreStruct, t->CurScore);
		return points;
	}

	void LastHit(TPinballComponent* comp)
	{
		if (comp == g_448a68)
			return;
		if (g_448a68)
			RuleCall(79, g_448a68); // the last hit moved on
		g_448a68 = comp;
	}

	int ScoreIndex(TPinballComponent* comp, int index) // 0x42c700: the part's own scores (DAT)
	{
		LastHit(comp);
		auto points = (comp ? comp->get_scoring(index) : 0) * g_448a80;
		ft2_floaters::EmitScore(comp, points); // 0x4018ec
		return AddScore(points);
	}

	int ScoreHit(TPinballComponent* comp, int points) // 0x42c768 add_score
	{
		points *= g_448a80;
		LastHit(comp);
		ft2_floaters::EmitScore(comp, points);
		return AddScore(points);
	}

	int AddJackpot(TPinballComponent*, int points) // 0x42c7c8: times the multiplier, up to 10,000,000, in box 3
	{
		auto t = Table();
		t->JackpotScore = std::min(t->JackpotScore + points * g_448a80, 10000000);
		char text[128];
		snprintf(text, sizeof text, Text(2041).c_str(), static_cast<long>(t->JackpotScore)); // Jackpot \n %ld
		Box(3, text, Forever);
		return t->JackpotScore;
	}

	// ---- missions (0x42cd20 - 0x42d334) ----
	int g_44353c = 0;                 // the mission
	int g_448aac[6] = {};             // missions done (count, then...)
	int g_448ac4[5] = {};             // each mission done
	int g_448ad8 = 0, g_448adc = 0;   // its time limit and the countdown
	int Music[7] = {1, 2, 3, 4, 5, 6, 7}; // 0x448a84 - 0x448a9c: tabf1..7
	float g_443540[5] = {30.0f, 25.0f, 35.0f, 25.0f, 1.0e9f};
	component_tag_base* g_443554[5] = {&mode_lite1, &mode_lite2, &mode_lite3, &mode_lite4, &mode_lite5};

	void MissionChoose(); // 0x42cd20
	void MissionStart();  // 0x42d16c
	void MissionDone();   // 0x42cfb4
	void MissionCode(int code, TPinballComponent* caller); // 0x42d334

	// 0x42c5d4: a hit while the next mission waits to be chosen picks it (not the cornfield, the drain, the plunger,
	// s_onew01)
	void ChooseOnHit(int code, TPinballComponent* caller)
	{
		if (code != 76 && code != 88 && code != 86)
			return;
		for (auto part : {&corn_sink_1, &corn_sink_2, &corn_sink_3})
			if (caller == part->GetComponent())
				return;
		if (caller == drain.GetComponent() || caller == plunger.GetComponent() || caller == s_onew01.GetComponent())
			return;
		if (g_448a74)
		{
			FloaterRelease(g_448a74);
			FloaterRelease(g_448a78);
			FloaterRelease(g_448a7c);
		}
		g_448a6c = 0;
		Msg(v_lite65, 28, 0.0f);
		if (!g_448a70)
			MissionCode(101, caller);
	}

	// ---- the ball save light v_lite81 (0x42cb84 - 0x42ccb4) ----
	int g_448aa4 = 0, g_448aa8 = 0;

	void SaveLightOff(int, void*) // 0x42cb84
	{
		g_448aa8 = 0;
		Msg(v_lite81, 28, 0.0f);
	}

	void SaveLightFlash(int, void*) // 0x42cba4: the last 5 s flashing
	{
		g_448aa4 = 0;
		Msg(v_lite81, 4, 0.0f);
		g_448aa8 = timer::set(5.0f, nullptr, SaveLightOff);
	}

	void BallSave(float seconds) // 0x42cbdc
	{
		KillTimer(g_448aa4);
		KillTimer(g_448aa8);
		if (seconds > 0.0f && !Table()->TiltLockFlag)
		{
			if (seconds > 5.0f)
			{
				Msg(v_lite81, 27, 0.0f);
				g_448aa4 = timer::set(seconds - 5.0f, nullptr, SaveLightFlash);
			}
			else
			{
				Msg(v_lite81, 4, 0.0f);
				g_448aa8 = timer::set(seconds, nullptr, SaveLightOff);
			}
		}
		else
			Msg(v_lite81, 28, 0.0f);
	}

	float BallSaveLeft() // 0x42ccb4
	{
		if (g_448aa4)
			return TimeLeft(g_448aa4) + 5.0f;
		if (g_448aa8)
			return TimeLeft(g_448aa8);
		return 0.0f;
	}

	void MissionsClear() // 0x42ccf8
	{
		for (auto& v : g_448aac)
			v = 0;
	}

	// 0x42cd20: the next mission, at random among those not done; Re-assemble Abductee once the other four are
	void MissionChoose()
	{
		auto& done = g_448ac4;
		if (done[0] && done[1] && done[2] && done[3] && done[4])
			for (auto& d : done)
				d = 0;
		if (done[0] && done[1] && done[2] && done[3])
			g_44353c = 4;
		else
			do
				g_44353c = Rand() % 4;
			while (done[g_44353c]);
		g_448a70 = 0;
		static const int next[5] = {3266, 3267, 3268, 3269, 3270}; // Next Mission: ...
		Msg(*g_443554[g_44353c], 4, 0.0f);
		BoxText(5, next[g_44353c], Forever);
		Msg(v_lite66, 4, 0.0f);
	}

	void AbductEnd();       // 0x42e034
	void BigfootEnd();      // 0x42f68c
	void JoyRideEnd();      // 0x42d6a8
	void ReassembleEnd();   // 0x42e35c

	void MissionStop() // 0x42ceb0
	{
		KillTimer(g_448ad8);
		if (!g_448a70)
			return;
		PlayMusic(Music[0]);
		switch (g_44353c)
		{
		case 0:
			Msg(v_lite66, 28, 0.0f);
			BoxText(5, 3271, Forever); // Crop Circle Finished
			Box(4, "", Forever);
			break;
		case 1:
			AbductEnd();
			BoxText(5, 3272, Forever);
			break;
		case 2:
			BigfootEnd();
			BoxText(5, 3273, Forever);
			break;
		case 3:
			JoyRideEnd();
			BoxText(5, 3274, Forever);
			break;
		case 4:
			ReassembleEnd();
			BoxText(5, 3275, Forever);
			break;
		default:
			break;
		}
	}

	void MissionDone() // 0x42cfb4
	{
		if (g_44353c >= 0 && g_44353c <= 4)
		{
			if (g_448a70)
			{
				g_448ac4[g_44353c] = 1;
				Msg(*g_443554[g_44353c], 27, 0.0f);
				g_448aac[0]++;
			}
			else
				Msg(*g_443554[g_44353c], 28, 0.0f);
		}
		MissionStop();
		auto& done = g_448ac4;
		if (done[0] && done[1] && done[2] && done[3] && done[4])
		{
			for (auto& d : done)
				d = 0;
			for (auto light : g_443554)
				Msg(*light, 28, 0.0f);
		}
	}

	void MissionClock(int, void*) // 0x42d0cc: the time left in box 6
	{
		auto left = TimeLeft(g_448ad8);
		if (g_448ad8 && left > 0.0f)
		{
			BoxNumber(6, std::lround(left), Forever);
			g_448adc = timer::set(0.1f, nullptr, MissionClock);
		}
		else
		{
			Box(6, "", Forever);
			timer::kill(MissionClock);
			g_448adc = 0;
		}
	}

	void MissionTimeUp(int, void*) // 0x42d154
	{
		g_448ad8 = 0;
		MissionCode(103, nullptr);
	}

	void AbductStart();      // 0x42dff4
	void BigfootStart();     // 0x42f62c
	void JoyRideStart();     // 0x42d560
	void ReassembleStart();  // 0x42e31c

	void MissionStart() // 0x42d16c
	{
		if (g_448a70)
			return;
		g_448a70 = 1;
		timer::kill(MissionTimeUp);
		g_448ad8 = 0;
		timer::kill(MissionClock);
		g_448adc = 0;
		if (g_443540[g_44353c] != 1.0e9f)
		{
			g_448ad8 = timer::set(g_443540[g_44353c], nullptr, MissionTimeUp);
			g_448adc = timer::set(0.1f, nullptr, MissionClock);
		}
		Msg(v_lite66, 28, 0.0f);
		switch (g_44353c)
		{
		case 0:
			Play(wave46);
			PlayMusic(Music[1]);
			BoxText(5, 3276, Forever); // Mission: Make Crop Circles
			Msg(v_lite66, 4, 0.0f);
			break;
		case 1:
			PlayMusic(Music[2]);
			BoxText(5, 3277, Forever);
			AbductStart();
			break;
		case 2:
			PlayMusic(Music[3]);
			BoxText(5, 3278, Forever);
			BigfootStart();
			break;
		case 3:
			PlayMusic(Music[4]);
			BoxText(5, 3279, Forever);
			JoyRideStart();
			break;
		case 4:
			PlayMusic(Music[5]);
			BoxText(5, 3280, Forever);
			ReassembleStart();
			break;
		default:
			break;
		}
	}

	void MissionRestart(int mission) // 0x42d314
	{
		MissionStop();
		g_44353c = mission;
		g_448a70 = 0;
		MissionStart();
	}

	void MissionCode(int code, TPinballComponent*) // 0x42d334: 101 choose, 102 start, 103 done (and choose)
	{
		if (code == 101)
			MissionChoose();
		else if (code == 102)
			MissionStart();
		else if (code == 103)
		{
			MissionDone();
			MissionCode(101, nullptr);
		}
	}

	// ---- the table's messages (0x42c8ac) and the engine's notices (0x42cac0) ----
	int g_448aa0 = 0; // the next tilt warning (texts 3259-3261)

	void Notice(int event) // 0x42cac0
	{
		if (event == 0x5f)
		{
			Box(4, Text(3259 + g_448aa0), 5.0f);
			if (++g_448aa0 > 2)
				g_448aa0 = 0;
		}
		else if (event == 0x60)
			Box(4, Text(3262), 5.0f); // TILT!!!
	}
}
