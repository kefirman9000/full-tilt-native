// Alien Daze rules, translated from Alien.exe alien\src\control.cpp (see ft2_alien_rules.h).
//
// Conventions as ft2_hero.cpp: each function carries its original address, data globals keep their address in
// their name (g_448a70), messages are written in Full Tilt 2 numbers through Msg() (ft2/ft1_engine.md).
// All 127 functions translated; the rules Alien Daze plays with (FT2_ALIEN_OLD=1: the earlier ones).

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
#include "loader.h"
#include "midi.h"
#include "pb.h"
#include "score.h"
#include "table_art.h"
#include "timer.h"
#include "TBall.h"
#include "TCollisionComponent.h"
#include "TKickout.h"
#include "TLight.h"
#include "TBumper.h"
#include "TPinballComponent.h"
#include "TPinballTable.h"
#include "TSink.h"
#include "TSound.h"
#include "translations.h"
#include "TTextBox.h"
#include "TBlocker.h"
#include "TRamp.h"
#include "TFlagSpinner.h"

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
		case 57: return MessageCode::TBlockerDisable;       // FT1 55: down frame by frame (after value s)
		case 58: return MessageCode::TBlockerEnable;        // FT1 56: up
		case 59: return MessageCode::Ft1BlockerSetPosition; // FT1 57
		case 60: return MessageCode::Ft1BlockerMoveTo;      // FT1 58
		case 61: return MessageCode::Ft1BlockerShowLast;    // FT1 59
		case 62: return MessageCode::Ft1BlockerHide;        // FT1 60
		case 71: return MessageCode::Ft1BlockerTimer;       // FT1 69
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
			ftlog::Line("Alien Daze rules: FT2 message " + std::to_string(code) + " not mapped yet");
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

	void Activate(component_tag_base& tag, bool on) // a part's +4
	{
		if (auto comp = tag.GetComponent())
			comp->ActiveFlag = on;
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

	// A tag's own int (+0x8): Alien keeps a part's state there
	std::unordered_map<component_tag_base*, int> TagFields;

	int& Field(component_tag_base& tag)
	{
		return TagFields[&tag];
	}

	void AnimMsg(component_tag_base& tag, int code, float value) // type 1044 (hero.exe 0x40b5b4 decoded)
	{
		if (auto animation = dynamic_cast<TFT2Animation*>(tag.GetComponent()))
			animation->Ft2Message(code, value);
	}

	// FT2's TLightGroup (mad.exe 0x40f780, the same class in every FT2 exe) numbers its messages as this engine's
	// TLightGroup plus 6: 30 step backward ... 40 reset, 41 turn on at index ... 52 start flasher (43 / 44 the on and
	// light counts). Below 30 the group passes a light message to each light.
	void GroupMsg(component_tag_base& tag, int code, float value)
	{
		auto comp = tag.GetComponent();
		if (!comp)
			return;
		if (code >= 30 && code <= 53)
			comp->Message(static_cast<MessageCode>(code - 6), value);
		else
			comp->Message(Ft2Code(code), value);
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

	int Emit(int style, TPinballComponent* comp, const std::string& text, float seconds) // 0x401588 wrappers
	{
		return ft2_floaters::EmitText(style, comp, text.c_str(), 0, 0, seconds);
	}

	int EmitId(int style, TPinballComponent* comp, int textId, float seconds) // 0x401874 (style 1)
	{
		return ft2_floaters::EmitTextId(style, comp, textId, 0, 0, seconds);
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
	// the ball's bonus counts (0x448aac - 0x448ac0, cleared together by 0x42ccf8)
	int g_448aac = 0, g_448ab0 = 0, g_448ab4 = 0, g_448ab8 = 0, g_448abc = 0, g_448ac0 = 0;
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
		g_448aac = g_448ab0 = g_448ab4 = g_448ab8 = g_448abc = g_448ac0 = 0;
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
				g_448aac++;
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

	// ---- Take a Joy Ride (0x42d380 - 0x42d6a8): the sockets and the a_spot01-04 lights are kept and given back ----
	int g_448ae0 = 0;                   // sockets lit
	int g_448ae4 = 0, g_448ae8 = 0;     // (and saved)
	int g_448aec = 0;                   // v_lite83 saved
	int g_448af0[4] = {}, g_448b00[4] = {};
	int g_448b10 = 0, g_448b14 = 0;
	component_tag_base* g_443568[4] = {&socket01, &socket02, &socket03, &socket04};
	component_tag_base* g_443578[4] = {&a_spot04, &a_spot03, &a_spot02, &a_spot01};
	component_tag_base* g_443588[4] = {&v_lite74, &v_lite73, &v_lite75, &v_lite76};

	void Fn4302f0(); // 0x4302f0
	void Fn430328(); // 0x430328

	void JoyRideSave() // 0x42d380
	{
		g_448ae8 = g_448ae4;
		g_448aec = LightLit(v_lite83);
		for (int i = 0; i < 4; i++)
		{
			g_448af0[i] = Field(*g_443568[i]);
			g_448b00[i] = Field(*g_443578[i]);
		}
	}

	void JoyRideRestore() // 0x42d3f8
	{
		g_448ae4 = g_448ae8;
		if (g_448ae4)
			Fn4302f0();
		else
			Fn430328();
		Msg(v_lite83, g_448aec ? 27 : 28, 0.0f);
		g_448ae0 = 0;
		for (int i = 0; i < 4; i++)
		{
			if (g_448af0[i])
			{
				AnimMsg(*g_443568[i], 119, 2.0f);
				AnimMsg(*g_443568[i], 116, 2.0f);
				Field(*g_443568[i]) = 1;
				g_448ae0++;
			}
			else
			{
				AnimMsg(*g_443568[i], 119, -1.0f);
				AnimMsg(*g_443568[i], 117, -1.0f);
				Field(*g_443568[i]) = 0;
			}
			if (g_448b00[i] == 1)
			{
				Field(*g_443578[i]) = 1;
				Msg(*g_443588[i], 27, 0.0f);
			}
			else
			{
				Field(*g_443578[i]) = 0;
				Msg(*g_443588[i], 28, 0.0f);
			}
		}
	}

	void JoyRideStart() // 0x42d560
	{
		g_448b14 = 0;
		g_448b10 = 0;
		Play(wave64);
		JoyRideSave();
		Fn430328();
		for (auto socket : g_443568)
		{
			AnimMsg(*socket, 119, -1.0f);
			AnimMsg(*socket, 117, -1.0f);
			Field(*socket) = 0;
		}
		Msg(flames, 27, 0.0f);
		GroupMsg(port_ship_lights, 41, 0.0f);
		GroupMsg(starboard_ship_lights, 41, 0.0f);
		GroupMsg(port_ship_lights, 32, 0.05f);
		GroupMsg(starboard_ship_lights, 32, 0.05f);
		Msg(v_lite66, 4, 0.0f);
		Msg(v_lite94, 4, 0.0f);
		Msg(v_lite95, 4, 0.0f);
		Msg(v_lite96, 4, 0.0f);
		Msg(v_lite79, 1, 0.0f);
		GroupMsg(loop_lights, 33, 0.5f);
	}

	void JoyRideEnd() // 0x42d6a8
	{
		Msg(flames, 28, 0.0f);
		GroupMsg(port_ship_lights, 40, 0.0f);
		GroupMsg(starboard_ship_lights, 40, 0.0f);
		GroupMsg(port_ship_lights, 28, 0.0f);
		GroupMsg(starboard_ship_lights, 28, 0.0f);
		JoyRideRestore();
		Msg(v_lite66, 28, 0.0f);
		Msg(v_lite94, 28, 0.0f);
		Msg(v_lite95, 28, 0.0f);
		Msg(v_lite96, 28, 0.0f);
		GroupMsg(loop_lights, 40, 0.0f);
		GroupMsg(loop_lights, 28, 0.5f);
	}

	// ---- the launch: aim_wall and the posts (0x42d784 - 0x42d868) ----
	int g_448b1c = 0; // the ball was put back by the rules (no ball save)

	// 0x42d784 - a_gate01: FT2 63 when it has swung shut: aim_wall off, the posts up, the ball save 15 s the first
	// time each ball
	void Rule_42d784(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 63)
		{
			Activate(aim_wall, false);
			Activate(c_post10, true);
			Activate(c_post14, true);
			if (!g_448b1c)
				BallSave(15.0f);
			g_448b1c = 0;
		}
		else if (c == 1017)
			g_448b1c = 0;
	}

	void Rule_42d7e0(MessageCode code, TPinballComponent*) // s_onew01: the ball is out of the shooter lane
	{
		if (static_cast<int>(code) != 76)
			return;
		Activate(aim_wall, true);
		Msg(a_gate01, 59, 2.0f);
		Msg(a_gate01, 60, 0.0f);
		Msg(plunger, 1026, 0.0f);
	}

	void Rule_42d834(MessageCode code, TPinballComponent*) // s_onew02
	{
		if (static_cast<int>(code) != 76)
			return;
		Msg(a_gate02, 59, 2.0f);
		Msg(a_gate02, 60, 0.0f);
	}

	void Rule_42d868(MessageCode code, TPinballComponent* caller) // a kickout that just lets the ball go
	{
		if (static_cast<int>(code) == 76)
			Msg(caller, 66, -1.0f);
	}

	// ---- s_kout01: the ball is carried along the ship's path (0x42d888 - 0x42dcac) ----
	int g_448b24 = 0;     // carrying
	int g_448b28 = 0;     // the step on this leg
	float g_448b2c[3] = {}, g_448b38[3] = {}, g_448b44[3] = {}; // from, to, the step
	int g_448b50 = 0;     // the leg (0-9)
	int g_448b54 = 0;     // the stage (0-7): which a_sarc light, how slow
	int g_448b58 = 0;     // the timer
	int g_4435b8[8] = {5, 6, 7, 8, 9, 10, 11, 12};
	component_tag_base* g_443998[8] = {&a_sarc01, &a_sarc02, &a_sarc03, &a_sarc04, &a_sarc05, &a_sarc06,
	                                   &a_sarc07, &a_sarc08};
	const float g_4435d8[10][3] = {{34, 62, 28}, {6, 61, 28}, {-19, 63, 29}, {-38, 65, 29}, {-51, 68, 31},
	                               {-61, 72, 32}, {-68, 80, 33}, {-71, 93, 33}, {-68, 107, 32}, {-65, 119, 31}};

	TBall* HeldBall() // s_kout01 +0x81
	{
		auto kickout = dynamic_cast<TKickout*>(s_kout01.GetComponent());
		return kickout ? kickout->Ball : nullptr;
	}

	void CarryNext();

	void CarryStep(int, void*) // 0x42d888
	{
		auto ball = HeldBall();
		if (!ball)
			return;
		if (g_448b28 == 0)
		{
			g_448b2c[0] = ball->Position.X;
			g_448b2c[1] = ball->Position.Y;
			g_448b2c[2] = ball->Position.Z;
			for (int i = 0; i < 3; i++)
				g_448b44[i] = (g_448b38[i] - g_448b2c[i]) / static_cast<float>(g_4435b8[g_448b54]);
			g_448b58 = timer::set(0.03f, nullptr, CarryStep);
		}
		else if (g_4435b8[g_448b54] == g_448b28)
		{
			ball->Position.X = g_448b38[0];
			ball->Position.Y = g_448b38[1];
			ball->Position.Z = g_448b38[2];
			g_448b50++;
			g_448b58 = 0;
			CarryNext();
			return;
		}
		else
		{
			ball->Position.X = g_448b28 * g_448b44[0] + g_448b2c[0];
			ball->Position.Y = g_448b28 * g_448b44[1] + g_448b2c[1];
			ball->Position.Z = g_448b28 * g_448b44[2] + g_448b2c[2];
			g_448b58 = timer::set(0.03f, nullptr, CarryStep);
		}
		g_448b28++;
	}

	void SarcLightsOff(int, void*) // 0x42da10
	{
		g_448b58 = 0;
		for (auto light : g_443998)
			Msg(*light, 28, 0.0f);
	}

	// 0x42da44: the next leg of the path; at its end the ball is gone, the plunger serves another, the stage's
	// a_sarc light lights: 100,000 more each stage, the eighth 1,000,000 and the jackpot
	void CarryNext()
	{
		auto kickout = dynamic_cast<TKickout*>(s_kout01.GetComponent());
		auto ball = HeldBall();
		if (!kickout || !ball)
			return;
		if (g_448b50 != 10)
		{
			g_448b28 = 0;
			for (int i = 0; i < 3; i++)
				g_448b38[i] = g_4435d8[g_448b50][i];
			CarryStep(0, nullptr);
			return;
		}
		Play(wave04);
		Msg(*g_443998[g_448b54], 27, 0.0f);
		kickout->Ball = nullptr;
		auto t = Table();
		if (t->TiltLockFlag)
		{
			// the ball goes down the drain (its Collision at 0, 0, 0)
			if (auto drainPart = dynamic_cast<TCollisionComponent*>(drain.GetComponent()))
			{
				vector2 at{0.0f, 0.0f}, dir{0.0f, 0.0f};
				drainPart->Collision(ball, &at, &dir, 0.0f, nullptr);
			}
		}
		else
		{
			ball->Disable(); // 0x405864
			g_448b1c = 1;
			Msg(plunger, 1019, 0.0f);
			if (--t->MultiballCount < 0)
				t->MultiballCount = 0;
			if (g_448b54 < 7)
			{
				ScoreHit(g_443998[g_448b54]->GetComponent(), g_448b54 * 100000 + 100000);
				g_448b54++;
				g_448abc++;
			}
			else
			{
				ScoreHit(a_sarc08.GetComponent(), 1000000);
				AddJackpot(a_sarc08.GetComponent(), 1000000);
				g_448b58 = timer::set(0.5f, nullptr, SarcLightsOff);
				g_448b54 = 0;
			}
		}
		g_448b24 = 0;
	}

	void CarryStart(int, void*) // 0x42dc64: s_kout01 off, a_cover on, v_lite80 off, away
	{
		if (auto kickout = s_kout01.GetComponent())
			kickout->MessageField = 0; // +0x69
		Msg(s_kout01, 78, 0.0f);
		Msg(a_cover, 27, 0.0f);
		Msg(v_lite80, 28, 0.0f);
		CarryNext();
	}

	void Rule_42dcac(MessageCode code, TPinballComponent*) // s_kout01
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave02);
			Play(wave03);
			g_448b50 = 0;
			g_448b24 = 1;
			g_448b58 = timer::set(1.0f, nullptr, CarryStart);
		}
		else if (c == 1017)
		{
			if (g_448b24)
			{
				if (auto ball = HeldBall())
					ball->Disable();
				g_448b24 = 0;
			}
			KillTimer(g_448b58);
		}
	}

	// ---- the bumpers a_bmpr01..04 and the slingshots (0x42dd74, 0x42ded4) ----
	int g_448b20 = 0;  // bumper hits towards the tractor beam
	int g_448b5c = 0;  // the bumpers' value (0x440f00)
	int g_440f00[5] = {1500, 3000, 4500, 6000, 7500};

	// 0x42dd74: in single-ball play with no mission and nothing carried, the 11th hit says so, the 12th opens
	// s_kout01 (the tractor beam)
	void Rule_42dd74(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave01);
			ScoreHit(caller, g_440f00[std::min(g_448b5c, 4)]);
			AddJackpot(caller, 2000);
			if (g_448a70 || g_448b24 || Table()->MultiballCount != 1)
				return;
			if (++g_448b20 == 11)
				EmitId(1, a_cover.GetComponent(), 3001, 5.0f); // Bumpers Activate Tractor Beam
			else if (g_448b20 == 12)
			{
				g_448b20 = 0;
				Activate(s_kout01, true);
				Msg(a_cover, 28, 0.0f);
				Msg(v_lite80, 27, 0.0f);
			}
		}
		else if (c == 1017)
		{
			g_448b20 = 0;
			g_448b5c = 0;
			Activate(s_kout01, false);
			// +0x6d = 1: the kickout's own flag (kept by the engine part)
			Msg(a_cover, 27, 0.0f);
			Msg(v_lite80, 28, 0.0f);
		}
	}

	void Rule_42ded4(MessageCode code, TPinballComponent* caller) // a_rebo01 / a_rebo02: 350 (0x440fa0)
	{
		if (static_cast<int>(code) != 76)
			return;
		Play(wave01);
		ScoreHit(caller, 350);
	}

	// ---- targets that remember being hit (the tag's +0x8) (0x42df04, 0x42df4c) ----
	int TargetDown(TPinballComponent* comp, component_tag_base& tag) // 0x42df04
	{
		if (!comp || comp == tag.GetComponent())
			Field(tag) = 1;
		return Field(tag);
	}

	void TargetUp(component_tag_base& tag) // 0x42df4c
	{
		Msg(tag, 56, 0.0f);
		Field(tag) = 0;
	}

	// ---- Abduct Humans (0x42df88 - 0x42e088): 17 targets, each names someone abducted ----
	struct Abductee
	{
		component_tag_base* Target;
		component_tag_base* Light;
		int Floater;
	};
	Abductee g_4439c4[17] = {
		{&a_spot04, &v_lite74}, {&a_spot03, &v_lite73}, {&a_spot02, &v_lite75}, {&a_spot01, &v_lite76},
		{&a_spot05, &v_lite97}, {&a_spot06, &v_lite98}, {&a_drop07, &v_lite94}, {&a_drop06, &v_lite95},
		{&a_drop05, &v_lite96}, {&a_drop01, &recharge_lower_light}, {&a_drop02, &recharge_upper_light},
		{&a_drop09, &v_lite55}, {&a_drop10, &v_lite54}, {&a_drop11, &v_lite53}, {&a_drop12, &v_lite52},
		{&a_drop13, &v_lite51}, {&a_drop14, &v_lite50}};
	int g_448b60 = 0;                                     // the crowd (0-4)
	int g_448b64 = 0;                                     // abducted so far
	int g_443aa4[5] = {3132, 3149, 3166, 3183, 3200};     // each crowd's names
	component_tag<TSound>* g_443ab8[10] = {&wave51, &wave52, &wave53, &wave54, &wave55, &wave56, &wave57,
	                                       &wave58, &wave59, &wave60};

	void AbductRound() // 0x42df88: all up, their lights flashing, the next crowd
	{
		for (auto& a : g_4439c4)
		{
			TargetUp(*a.Target);
			Msg(*a.Light, 4, 0.0f);
		}
		if (++g_448b60 > 4)
			g_448b60 = 0;
	}

	void AbductStart() // 0x42dff4
	{
		Play(wave50);
		g_448b64 = 0;
		JoyRideSave();
		AbductRound();
	}

	void AbductNextRound() // 0x42e01c
	{
		Play(wave50);
		AbductRound();
	}

	void AbductEnd() // 0x42e034
	{
		for (auto& a : g_4439c4)
		{
			TargetUp(*a.Target);
			Msg(*a.Light, 28, 0.0f);
			if (a.Floater)
				FloaterRelease(a.Floater);
		}
		JoyRideRestore();
	}

	// 0x42e088: a target's first hit names the abductee; 20,000 + 2,000 each so far (up to 100,000); all 17: the
	// next crowd
	void AbductHit(int code, TPinballComponent* comp)
	{
		auto names = g_443aa4[g_448b60];
		bool all = true, any = false;
		if (code != 76)
			return;
		for (int i = 0; i < 17; i++)
		{
			auto& a = g_4439c4[i];
			if (comp == a.Target->GetComponent() && Field(*a.Target) == 0)
			{
				Field(*a.Target) = 1;
				any = true;
				EmitId(1, comp, names + i, 5.0f);
				Msg(*a.Light, 27, 0.0f);
			}
			if (Field(*a.Target) == 0)
				all = false;
		}
		if (any)
		{
			Play(*g_443ab8[Rand() % 10]);
			ScoreHit(comp, std::min(g_448b64 * 2000 + 20000, 100000));
			g_448b64++;
			g_448ab4++;
		}
		if (all)
			AbductNextRound();
	}

	// 0x42e1ac: the drop banks up, their floaters gone, v_lite55..50 off
	struct DropTarget
	{
		component_tag_base* Target;
		component_tag_base* Light;
		int Floater;
	};
	DropTarget g_443ae0[9] = {{&a_drop09}, {&a_drop10}, {&a_drop11}, {&a_drop12}, {&a_drop13}, {&a_drop14},
	                          {&a_drop07}, {&a_drop06}, {&a_drop05}};
	component_tag_base* g_443b64[6] = {&v_lite55, &v_lite54, &v_lite53, &v_lite52, &v_lite51, &v_lite50};

	void DropsUp()
	{
		for (int i = 0; i < 9; i++)
		{
			TargetUp(*g_443ae0[i].Target);
			if (g_443ae0[i].Floater)
				FloaterRelease(g_443ae0[i].Floater);
			if (i < 6)
				Msg(*g_443b64[i], 28, 0.0f);
		}
	}

	// ---- Re-assemble Abductee (0x42e208 - 0x42e510): the nine drop targets are body parts ----
	int g_448b68[6] = {};            // each part: 0 missing, 1 found, 2 a wrong one (a drop07..05 part)
	int g_448b80 = 0;                // the tracking device (s_sink02)
	int g_448b84 = 0, g_448b88 = 0;  // all found / a wrong part among them
	int g_448b8c = 0;                // the release timer

	void BodyFloatersOff() // 0x42e208
	{
		for (auto& d : g_443ae0)
			if (d.Floater)
				FloaterRelease(d.Floater);
	}

	void BodyParts() // 0x42e238: each target names its part (texts 3246-3254); v_lite55..50 flash
	{
		DropsUp();
		for (int i = 0; i < 9; i++)
			g_443ae0[i].Floater = Emit(1, g_443ae0[i].Target->GetComponent(), Text(3246 + i), Forever);
		for (auto light : g_443b64)
			Msg(*light, 4, 0.0f);
	}

	void ReassembleStart() // 0x42e31c
	{
		Play(wave77);
		BodyParts();
		for (auto& p : g_448b68)
			p = 0;
		g_448b88 = 0;
		g_448b84 = 0;
		g_448b80 = 0;
	}

	void ReassembleEnd() // 0x42e35c
	{
		GroupMsg(loop_lights, 40, 0.5f);
		GroupMsg(loop_lights, 28, 0.0f);
		GroupMsg(landing_lights, 40, 0.5f);
		GroupMsg(landing_lights, 28, 0.0f);
		DropsUp();
	}

	// 0x42e3b8: body part n hit by comp: the first six 100,000 (once), the last three are wrong parts (50,000)
	void BodyPartHit(TPinballComponent* comp, int n)
	{
		auto& d = g_443ae0[n];
		bool first = false;
		if (comp == d.Target->GetComponent())
		{
			if (d.Floater)
				FloaterRelease(d.Floater);
			if (Field(*d.Target) == 0)
			{
				Field(*d.Target) = 1;
				first = true;
			}
			if (n < 6)
				Msg(*g_443b64[n], 27, 0.0f);
		}
		if (!first)
			return;
		if (n < 6)
		{
			Play(wave78);
			if (g_448b68[n] != 2)
			{
				g_448b68[n] = 1;
				ScoreHit(comp, 100000);
			}
		}
		else
		{
			Play(wave80);
			ScoreHit(comp, 50000);
			if (n == 6)
				g_448b68[2] = 2;
			else if (n == 7)
				g_448b68[0] = 2;
			else if (n == 8)
				g_448b68[5] = 2;
		}
	}

	void ReleaseDone(int, void*) // 0x42e4d8: the jackpot at the landing
	{
		GroupMsg(loop_lights, 28, 0.0f);
		ScoreHit(s_ramp15.GetComponent(), Table()->JackpotScore);
		g_448b8c = 0;
	}

	void TrackingDevice(TPinballComponent* comp)
	{
		g_448b80 = 1;
		BoxText(4, 3257, Forever); // Tracking Device
		ScoreHit(comp, 250000);
		Msg(s_sink02, 67, -1.0f);
	}

	// 0x42e510: with the body whole, s_ramp15 releases the abductee (jackpot + 500,000), s_ramp13 keeps him
	// ("Eat for Lunch", the same); s_sink02 is the tracking device; the parts count up
	void ReassembleHit(int, TPinballComponent* comp)
	{
		if (g_448b84)
		{
			if (comp == s_ramp15.GetComponent())
			{
				GroupMsg(loop_lights, 40, 0.0f);
				GroupMsg(loop_lights, 28, 0.0f);
				GroupMsg(loop_lights, 4, 0.5f);
				g_448b8c = timer::set(2.0f, nullptr, ReleaseDone);
				BoxText(4, 3281, Forever); // Release Abductee
				Play(wave83);
				ScoreHit(comp, Table()->JackpotScore + 500000);
				Table()->JackpotScore = 1000000;
				AddJackpot(nullptr, 0);
				MissionDone();
				MissionChoose();
			}
			else if (comp == s_ramp13.GetComponent())
			{
				BoxText(4, 3256, Forever); // Eat for Lunch
				Play(wave82);
				ScoreHit(comp, Table()->JackpotScore + 500000);
				Table()->JackpotScore = 1000000;
				AddJackpot(nullptr, 0);
				MissionDone();
				MissionChoose();
			}
			else if (comp == s_sink02.GetComponent())
				TrackingDevice(comp);
			return;
		}
		if (comp == s_sink02.GetComponent())
			TrackingDevice(comp);
		for (int n = 0; n < 9; n++)
			BodyPartHit(comp, n);
		g_448b84 = 1;
		g_448b88 = 0;
		for (auto p : g_448b68)
		{
			if (!p)
				g_448b84 = 0;
			if (p == 2)
				g_448b88 = 1;
		}
		if (!g_448b84)
			return;
		if (g_448b88)
		{
			Play(wave86);
			ScoreHit(comp, 200000);
		}
		else
		{
			Play(wave85);
			ScoreHit(comp, 400000);
		}
		BodyFloatersOff();
		EmitId(1, s_ramp15.GetComponent(), 3281, 5.0f); // Release Abductee
		EmitId(1, s_ramp13.GetComponent(), 3282, 5.0f); // Keep Abductee
		Msg(v_lite79, 1, 0.0f);
		GroupMsg(loop_lights, 33, 0.5f);
		Msg(v_lite72, 1, 0.0f);
		GroupMsg(landing_lights, 33, 0.5f);
	}

	// ---- the space alien bank a_drop07..05 (0x42e82c - 0x42eabc) ----
	void SpaceBankUp(int, void*) // 0x42e82c
	{
		Msg(v_lite94, 28, 0.0f);
		Msg(v_lite95, 28, 0.0f);
		Msg(v_lite96, 28, 0.0f);
		TargetUp(a_drop07);
		TargetUp(a_drop06);
		TargetUp(a_drop05);
	}

	// 0x42e88c: during the Joy Ride the bank plays tag with the next vehicle (texts 3227-3235), 1,000,000
	void PlayTag(TPinballComponent* comp)
	{
		Play(wave69);
		ScoreHit(comp, 1000000);
		Emit(1, comp, Text(3227 + g_448b10), 5.0f);
		if (++g_448b10 > 8)
			g_448b10 = 0;
		SpaceBankUp(0, nullptr);
		Msg(v_lite94, 4, 0.0f);
		Msg(v_lite95, 4, 0.0f);
		Msg(v_lite96, 4, 0.0f);
	}

	// 0x42e964: all three down lights the magnet (s_mag01, v_lite84) - 50,000; in the Joy Ride the tag
	void SpaceBankHit(TPinballComponent* comp)
	{
		int down = 0;
		if (TargetDown(comp, a_drop07) == 1)
		{
			Msg(v_lite94, 27, 0.0f);
			down++;
		}
		if (TargetDown(comp, a_drop06) == 1)
		{
			Msg(v_lite95, 27, 0.0f);
			down++;
		}
		if (TargetDown(comp, a_drop05) == 1)
		{
			Msg(v_lite96, 27, 0.0f);
			down++;
		}
		bool joyRide = g_44353c == 3 && g_448a70;
		if (down == 3)
		{
			if (joyRide)
			{
				PlayTag(comp);
				return;
			}
			ScoreHit(comp, 50000); // 0x440ffc
			Msg(v_lite94, 15, 0.0f);
			Msg(v_lite95, 15, 0.0f);
			Msg(v_lite96, 15, 0.0f);
			Msg(v_lite84, 27, 0.0f);
			Msg(s_mag01, 77, 0.0f);
		}
		else if (joyRide)
			ScoreHit(comp, 25000);
		else
			ScoreHit(comp, 10000); // 0x440ff8
	}

	void AbductHit(int code, TPinballComponent* comp);
	void ReassembleHit(int code, TPinballComponent* comp);

	// 0x42eabc - a_drop07..05: the jackpot 5,000; the mission's own rule in Abduct Humans / Re-assemble
	void Rule_42eabc(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave09);
			AddJackpot(caller, 5000);
			if (g_44353c == 1 && g_448a70)
				AbductHit(c, caller);
			else if (g_44353c == 4 && g_448a70)
				ReassembleHit(c, caller);
			else
				SpaceBankHit(caller);
		}
		else if (c == 1017)
			SpaceBankUp(0, nullptr);
	}

	// ---- the recharge targets a_drop01 / 02 and the power reserve (0x42eb4c - 0x42ee54) ----
	int g_448b90 = 0;

	void RechargeUp(int, void*) // 0x42eb4c
	{
		TargetUp(a_drop01);
		TargetUp(a_drop02);
		Msg(recharge_upper_light, 28, 0.0f);
		Msg(recharge_lower_light, 28, 0.0f);
	}

	// 0x42eb8c: both down opens the power reserve (15,000) and lights the next of three reserve lights
	void RechargeHit(TPinballComponent* comp)
	{
		auto lower = TargetDown(comp, a_drop01);
		auto upper = TargetDown(comp, a_drop02);
		if (lower == 1)
			Msg(recharge_lower_light, 27, 0.0f);
		if (upper == 1)
			Msg(recharge_upper_light, 27, 0.0f);
		if (lower != 1 || upper != 1)
		{
			ScoreHit(comp, 6000); // 0x4411dc
			return;
		}
		Activate(power_reserve_intake, true);
		Activate(power_reserve_outlet, true);
		Msg(power_reserve_door, 27, 0.0f);
		Msg(power_reserve_light, 27, 0.0f);
		ScoreHit(comp, 15000); // 0x4411e0
		g_448b90 = timer::set(1.0f, nullptr, RechargeUp);
		int lit = 0;
		if (Msg(v_lite64, 2, 0.0f))
			lit++;
		if (Msg(v_lite63, 2, 0.0f))
			lit++;
		if (Msg(v_lite62, 2, 0.0f))
			lit++;
		component_tag_base* next = lit == 0 ? &v_lite64 : lit == 1 ? &v_lite63 : lit == 2 ? &v_lite62 : nullptr;
		if (next)
		{
			Msg(*next, 27, 0.0f);
			EmitId(1, next->GetComponent(), 3004, 5.0f); // Reserve Power
		}
	}

	void Rule_42ed5c(MessageCode code, TPinballComponent* caller) // a_drop01 / a_drop02
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave11);
			AddJackpot(caller, 5000);
			if (g_44353c == 1 && g_448a70)
				AbductHit(c, caller);
			else
				RechargeHit(caller);
		}
		else if (c == 1017)
		{
			KillTimer(g_448b90);
			TargetUp(a_drop01);
			TargetUp(a_drop02);
			Msg(recharge_upper_light, 28, 0.0f);
			Msg(recharge_lower_light, 28, 0.0f);
			Msg(v_lite64, 28, 0.0f);
			Msg(v_lite63, 28, 0.0f);
			Msg(v_lite62, 28, 0.0f);
		}
	}

	// 0x42ee54: a reserve used: the last lit goes out; with the last one the power reserve closes
	void ReserveUsed()
	{
		int lit = 0;
		if (Msg(v_lite64, 2, 0.0f))
			lit++;
		if (Msg(v_lite63, 2, 0.0f))
			lit++;
		if (Msg(v_lite62, 2, 0.0f))
			lit++;
		if (lit == 1)
		{
			Msg(v_lite64, 28, 0.0f);
			Activate(power_reserve_intake, false);
			Activate(power_reserve_outlet, false);
			Msg(power_reserve_light, 28, 0.0f);
			Msg(power_reserve_door, 28, 0.0f);
		}
		else if (lit == 2)
			Msg(v_lite63, 28, 0.0f);
		else if (lit == 3)
			Msg(v_lite62, 28, 0.0f);
	}

	// 0x42ef54 - power_reserve_intake / _outlet: the ball goes through (out of the outlet); FT2 72 (its timer) uses
	// a reserve; a new ball closes it
	void Rule_42ef54(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			Msg(power_reserve_outlet, 67, -1.0f);
		else if (c == 72)
			ReserveUsed();
		else if (c == 1017)
		{
			Activate(power_reserve_intake, false);
			Activate(power_reserve_outlet, false);
			Msg(power_reserve_door, 28, 0.0f);
			Msg(power_reserve_light, 28, 0.0f);
		}
	}

	// ---- the drop bank a_drop09..14: the score multiplier (0x42efc8, 0x42f19c) ----
	int g_448b94 = 0; // the bank's value (0x441318)
	int g_441318[5] = {5000, 10000, 15000, 20000, 30000};
	component_tag_base* MultBank[6] = {&a_drop09, &a_drop10, &a_drop11, &a_drop12, &a_drop13, &a_drop14};

	void Rule_42f19c(MessageCode code, TPinballComponent* caller);

	// 0x42efc8: all six down: 50,000, the bank back up, the multiplier up (to 3, "2X" / "3X" in box 9)
	void MultBankHit(TPinballComponent* comp)
	{
		int down[6];
		for (int i = 0; i < 6; i++)
			down[i] = TargetDown(comp, *MultBank[i]);
		for (int i = 0; i < 6; i++)
			if (down[i] == 1)
				Msg(*g_443b64[i], 27, 0.0f);
		bool all = true;
		for (auto d : down)
			all = all && d == 1;
		if (!all)
		{
			ScoreHit(comp, g_441318[std::min(g_448b94, 4)]);
			return;
		}
		Play(wave06);
		ScoreHit(comp, 50000);
		Rule_42f19c(static_cast<MessageCode>(1026), nullptr);
		if (++g_448b94 > 4)
			g_448b94 = 0;
		if (++g_448a80 > 3)
			g_448a80 = 3;
		if (g_448a80 > 1)
			BoxText(9, 3283 + g_448a80, Forever);
	}

	// 0x42f19c - a_drop09..14: the jackpot 5,000; the mission's own rule in Abduct Humans / Re-assemble; 1017 the
	// multiplier back to 1; 1026 the bank up
	void Rule_42f19c(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave06);
			AddJackpot(caller, 5000);
			if (g_44353c == 1 && g_448a70)
				AbductHit(c, caller);
			else if (g_44353c == 4 && g_448a70)
				ReassembleHit(c, caller);
			else
				MultBankHit(caller);
			return;
		}
		if (c == 1017)
		{
			g_448b94 = 0;
			g_448a80 = 1;
			Box(9, "", Forever);
		}
		else if (c != 1026)
			return;
		for (auto target : MultBank)
			Msg(*target, 56, 0.0f);
		for (auto target : MultBank)
			Field(*target) = 0;
		for (auto light : g_443b64)
			Msg(*light, 28, 0.0f);
	}

	// ---- Re-capture Bigfoot: his footprints (0x42f364 - 0x42f474) ----
	component_tag_base* Path1[6] = {&Path1Print01, &Path1Print02, &Path1Print03, &Path1Print04, &Path1Print05,
	                                &Path1Print06};
	component_tag_base* Path2[8] = {&Path2Print01, &Path2Print02, &Path2Print03, &Path2Print04, &Path2Print05,
	                                &Path2Print06, &Path2Print07, &Path2Print08};
	component_tag_base* Path3[4] = {&Path3Print01, &Path3Print02, &Path3Print03, &Path3Print04};
	component_tag_base* Path4[3] = {&Path4Print01, &Path4Print02, &Path4Print03};
	component_tag_base* Path5[1] = {&Path5Print01};
	component_tag_base* Path6[14] = {&Path6Print01, &Path6Print02, &Path6Print03, &Path6Print04, &Path6Print05,
	                                 &Path6Print06, &Path6Print07, &Path6Print08, &Path6Print09, &Path6Print10,
	                                 &Path6Print11, &Path6Print12, &Path6Print13, &Path6Print14};

	component_tag_base** FootPath(int n) // 0x42f364: path n (1-5), 0 the long one
	{
		static component_tag_base** paths[6] = {Path6, Path1, Path2, Path3, Path4, Path5};
		return paths[n];
	}

	int FootPathLength(int n) // 0x42f3ac
	{
		static const int lengths[6] = {14, 6, 8, 4, 3, 1};
		return lengths[n];
	}

	void BigfootAppears(component_tag_base& spot) // 0x42f3f4
	{
		Play(wave63);
		Emit(1, spot.GetComponent(), Text(3217), 1.0f); // Bigfoot
		Msg(spot, 56, 0.0f);
		Field(spot) = 0;
	}

	void BigfootGone(component_tag_base& spot) // 0x42f474
	{
		Msg(spot, 55, 0.0f);
		Field(spot) = 1;
	}

	// ---- Re-capture Bigfoot (0x42f498 - 0x42f74c): he stands at one of six spots for 5 s, then walks the path to
	// the next, its prints lighting one by one ----
	int g_448b98 = 0, g_448b9c = 0; // his timers (standing, walking)
	int g_448ba0 = 0;               // the spot / path
	int g_448ba4 = 0;               // prints lit
	float g_448ba8 = 0.0f;          // a print's time
	component_tag_base* g_443bdc[6] = {&a_bigfoot01, &a_bigfoot02, &a_bigfoot03, &a_bigfoot04, &a_bigfoot05,
	                                   &a_bigfoot06};

	void BigfootMoves(int, void*);

	void BigfootWalks(int, void*) // 0x42f498
	{
		timer::kill(BigfootMoves);
		timer::kill(BigfootWalks);
		g_448b98 = 0;
		g_448b9c = 0;
		auto path = FootPath(g_448ba0);
		auto length = FootPathLength(g_448ba0);
		if (g_448ba4 == length)
		{
			BigfootAppears(*g_443bdc[g_448ba0]);
			g_448b98 = timer::set(5.0f, g_443bdc[g_448ba0], BigfootMoves);
			for (int i = 0; i < length; i++)
				Msg(*path[i], 28, 0.0f);
			g_448b9c = 0;
		}
		else
		{
			auto print = path[g_448ba4++];
			Msg(*print, 27, 0.0f);
			g_448b9c = timer::set(g_448ba8, nullptr, BigfootWalks);
		}
	}

	void BigfootMoves(int, void*) // 0x42f58c: he leaves his spot for the next one
	{
		timer::kill(BigfootMoves);
		timer::kill(BigfootWalks);
		g_448b98 = 0;
		g_448b9c = 0;
		auto& spot = *g_443bdc[g_448ba0];
		if (Field(spot) == 0)
			BigfootGone(spot);
		if (++g_448ba0 > 5)
			g_448ba0 = 0;
		g_448ba4 = 0;
		g_448ba8 = 1.5f / static_cast<float>(FootPathLength(g_448ba0) + 1);
		g_448b9c = timer::set(g_448ba8, nullptr, BigfootWalks);
	}

	void BigfootStart() // 0x42f62c
	{
		Play(wave61);
		BigfootEnd();
		g_448ba0 = Rand() % 6;
		BigfootAppears(*g_443bdc[g_448ba0]);
		g_448b98 = timer::set(5.0f, g_443bdc[g_448ba0], BigfootMoves);
	}

	void BigfootEnd() // 0x42f68c
	{
		timer::kill(BigfootMoves);
		timer::kill(BigfootWalks);
		g_448b98 = 0;
		g_448b9c = 0;
		for (auto spot : g_443bdc)
			BigfootGone(*spot);
		for (int n = 0; n < 6; n++)
		{
			auto path = FootPath(n);
			for (int i = 0; i < FootPathLength(n); i++)
				Msg(*path[i], 28, 0.0f);
		}
	}

	// 0x42f74c - a_bigfoot01..06: caught, 100,000; he appears at another spot
	void Rule_42f74c(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave62);
			timer::kill(BigfootMoves);
			timer::kill(BigfootWalks);
			g_448b98 = 0;
			g_448b9c = 0;
			for (auto spot : g_443bdc)
				BigfootGone(*spot);
			ScoreHit(caller, 100000);
			do
				g_448ba0 = Rand() % 6;
			while (g_443bdc[g_448ba0]->GetComponent() == caller);
			BigfootAppears(*g_443bdc[g_448ba0]);
			g_448b98 = timer::set(5.0f, g_443bdc[g_448ba0], BigfootMoves);
		}
		else if (c == 1017)
			BigfootEnd();
	}

	// 0x42f848 - a_roll01..05: the lanes
	void Rule_42f848(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		if (caller == a_roll01.GetComponent())
		{
			Play(wave40);
			ScoreHit(caller, 10000);
		}
		if (caller == a_roll05.GetComponent())
		{
			Play(wave40);
			ScoreHit(caller, 25000);
		}
		if (caller == a_roll02.GetComponent())
		{
			Play(wave41);
			ScoreHit(caller, 10000);
		}
		if (caller == a_roll03.GetComponent())
		{
			Play(wave41);
			ScoreHit(caller, 5000);
		}
		if (caller == a_roll04.GetComponent())
		{
			Play(wave41);
			ScoreHit(caller, 5000);
		}
	}

	// ---- the landing gear a_spot04..01 with v_lite74/73/75/76 (0x42f91c, 0x42f96c) ----
	void GearDown(component_tag_base& light) // 0x42f91c
	{
		Msg(light, 27, 0.0f);
		if (g_448ae4)
		{
			Msg(v_lite83, 27, 0.0f);
			EmitId(1, v_lite83.GetComponent(), 3003, 5.0f); // Spacecraft Lock Enabled
		}
	}

	// 0x42f96c: each spot lowers its gear ("Gear Lowered" until the lock is on); all four with the lock on 15,000,
	// else 7,500 (15,000 with the lock on)
	void GearHit(TPinballComponent* comp)
	{
		int before[4], now[4];
		for (int i = 0; i < 4; i++)
			before[i] = Field(*g_443578[i]);
		for (int i = 0; i < 4; i++)
			now[i] = TargetDown(comp, *g_443578[i]);
		for (int i = 0; i < 4; i++)
			if (!before[i] && now[i] == 1)
			{
				GearDown(*g_443588[i]);
				if (!g_448ae4)
					EmitId(1, comp, 3002, 5.0f); // Gear Lowered
			}
		if (now[0] == 1 && now[1] == 1 && now[2] == 1 && now[3] == 1 && g_448ae4)
		{
			Play(wave08);
			ScoreHit(comp, 15000);
		}
		else if (g_448ae4)
			ScoreHit(comp, 7500 * 2);
		else
			ScoreHit(comp, 7500);
	}

	// 0x42fb24 - a_spot01..04: the jackpot 5,000; Abduct Humans' rule, else the landing gear
	void Rule_42fb24(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		Play(wave07);
		AddJackpot(caller, 5000);
		if (g_44353c == 1 && g_448a70)
			AbductHit(76, caller);
		else
			GearHit(caller);
	}

	// ---- a_spot05 / 06: the extra ball (0x42fb8c, 0x42fc60) ----
	int g_448bac = 0; // the extra ball lit (v_lite65)
	int g_448bb0 = 0;

	void ExtraBallSpots(TPinballComponent* comp) // 0x42fb8c: both: 30,000 and the extra ball lit, once
	{
		auto a = TargetDown(comp, a_spot05);
		auto b = TargetDown(comp, a_spot06);
		if (a == 1)
			Msg(v_lite97, 27, 0.0f);
		if (b == 1)
			Msg(v_lite98, 27, 0.0f);
		if (a == 1 && b == 1 && !g_448bb0 && !g_448bac && !Table()->ExtraBalls)
		{
			Play(wave13);
			ScoreHit(comp, 30000); // 0x44192c
			Msg(v_lite65, 4, 0.0f);
			g_448bac = 1;
		}
		else
			ScoreHit(comp, 10000); // 0x441928
	}

	void Rule_42fc60(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave13);
			AddJackpot(caller, 5000);
			if (g_44353c == 1 && g_448a70)
				AbductHit(c, caller);
			else
				ExtraBallSpots(caller);
		}
		else if (c == 1017)
		{
			TargetUp(a_spot05);
			TargetUp(a_spot06);
			Msg(v_lite97, 28, 0.0f);
			Msg(v_lite98, 28, 0.0f);
			Msg(v_lite69, 4, 0.0f);
			Msg(v_lite68, 4, 0.0f);
			Msg(v_lite67, 4, 0.0f);
			Msg(v_lite65, 28, 0.0f);
			g_448bb0 = 0;
			Box(8, "", Forever);
			g_448bac = 0;
		}
	}

	void Rule_42fd70(MessageCode code, TPinballComponent* caller) // the spinner: FT2 75, a turn
	{
		if (static_cast<int>(code) != 75)
			return;
		Play(wave45);
		ScoreHit(caller, 1000); // 0x4419a0
		AddJackpot(caller, 15000);
	}

	// ---- the stun magnet s_mag01 and stun_kickout (0x42fdb0 - 0x42ff6c) ----
	int g_448bb4 = 0; // stunned
	int g_448bb8 = 0; // the timer
	component_tag_base* g_443cb4[8] = {&v_lite85, &v_lite86, &v_lite87, &v_lite88, &v_lite89, &v_lite90,
	                                   &v_lite91, &v_lite92};

	void StunOff() // 0x42fdb0
	{
		g_448bb4 = 0;
		KillTimer(g_448bb8);
		Msg(v_lite84, 28, 0.0f);
		GroupMsg(stun_lights, 40, 0.0f);
		GroupMsg(stun_lights, 28, 0.0f);
		Msg(s_mag01, 78, 0.0f);
		Msg(stun_kickout, 78, 0.0f);
		Msg(v_lite94, 28, 0.0f);
		Msg(v_lite95, 28, 0.0f);
		Msg(v_lite96, 28, 0.0f);
		TargetUp(a_drop07);
		TargetUp(a_drop06);
		TargetUp(a_drop05);
	}

	// 0x42ff6c: stun_kickout shoots at the stun light that is lit (its attribute 501 point), from its middle
	void StunShoot()
	{
		auto kickout = dynamic_cast<TKickout*>(stun_kickout.GetComponent());
		int lit = 0;
		for (; lit < 8; lit++)
		{
			auto light = dynamic_cast<TLight*>(g_443cb4[lit]->GetComponent());
			if (light && light->LightOnFlag) // +0x39
				break;
		}
		if (kickout && lit < 8)
		{
			auto& box = kickout->AABB;
			float cx = (box.XMax + box.XMin) * 0.5f, cy = (box.YMax + box.YMin) * 0.5f;
			auto light = g_443cb4[lit]->GetComponent();
			auto point = light ? loader::query_float_attribute(light->GroupIndex, 0, 501) : nullptr;
			vector3 dir{(point ? point[0] : 0.0f) - cx, (point ? point[1] : 0.0f) - cy, 0.0f};
			maths::normalize_2d(dir); // 0x429f38
			kickout->BallThrowDirection = dir;
		}
		Play(wave44);
		Msg(stun_kickout, 66, -1.0f);
		StunOff();
	}

	void StunTimeUp(int, void*) // 0x42fe8c
	{
		g_448bb8 = 0;
		StunShoot();
	}

	// 0x42fea0 - s_mag01: 250,000; the stun lights chase; stun_kickout on; 15 s to shoot
	void Rule_42fea0(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Play(wave43);
			ScoreHit(caller, 250000);
			g_448bb4 = 1;
			Msg(v_lite85, 27, 0.0f);
			GroupMsg(stun_lights, 33, 0.05f);
			Msg(stun_kickout, 77, 0.0f);
			KillTimer(g_448bb8);
			g_448bb8 = timer::set(15.0f, nullptr, StunTimeUp);
		}
		else if (c == 1017)
		{
			KillTimer(g_448bb8);
			StunOff();
		}
	}

	void Rule_43007c(MessageCode code, TPinballComponent* caller) // 25,000 and wave93
	{
		if (static_cast<int>(code) != 76)
			return;
		Play(wave93);
		ScoreHit(caller, 25000);
	}

	// ---- the plunger (0x4300ac) ----
	int g_448bbc = 0; // relaunched: s_onew03 stays off

	void TableRules(int code); // 0x42c8ac

	void Rule_4300ac(MessageCode code, TPinballComponent*)
	{
		switch (static_cast<int>(code))
		{
		case 1004: // pulled
			Play(wave90);
			break;
		case 1005: // released
			if (Table()->TiltLockFlag)
				break;
			Play(wave91);
			Activate(s_onew03, false);
			Activate(c_post10, false);
			Activate(c_post14, false);
			Msg(v_lite69, 28, 0.0f);
			Msg(v_lite68, 28, 0.0f);
			Msg(v_lite67, 28, 0.0f);
			break;
		case 1011: // tilt
			Activate(s_onew03, false);
			Activate(c_post10, false);
			Activate(c_post14, false);
			break;
		case 1016: // the ball fed
			if (!g_448bbc)
				Activate(s_onew03, true);
			g_448bbc = 0;
			break;
		case 1017: // a new ball: the table's rules hear it
			Activate(aim_wall, false);
			Play(wave01);
			PlayMusic(Music[0]);
			TableRules(1017);
			g_448b64 = 0;
			g_448a70 = 0;
			break;
		case 1019: // relaunched
			Activate(s_onew03, false);
			Activate(c_post10, false);
			Activate(c_post14, false);
			g_448bbc = 1;
			break;
		default:
			break;
		}
	}

	// 0x43022c: the ball at the space elevator (the engine's ball at a point, 0x405884) is put at its height
	// (+0x15c) and handed to the elevator part (its +0x18 call with 0,0,0 / 1,0,0)
	void SpaceElevator()
	{
		auto elevator = dynamic_cast<TCollisionComponent*>(space_elevator.GetComponent());
		if (!elevator)
			return;
		auto& box = elevator->AABB;
		float x = (box.XMin + box.XMax) * 0.5f, y = (box.YMin + box.YMax) * 0.5f;
		TBall* ball = nullptr;
		float best = 1e9f;
		for (auto b : Table()->BallList)
		{
			if (!b->ActiveFlag)
				continue;
			auto d = (b->Position.X - x) * (b->Position.X - x) + (b->Position.Y - y) * (b->Position.Y - y);
			if (d < best)
			{
				best = d;
				ball = b;
			}
		}
		if (!ball)
			return;
		ball->Position.Z = ball->Radius; // +0x15c
		vector2 at{0.0f, 0.0f}, dir{1.0f, 0.0f};
		elevator->Collision(ball, &at, &dir, 0.0f, nullptr);
	}

	// ---- the cow and the gang (0x4302f0, 0x430328): the spacecraft lock ----
	void Fn4302f0() // the lock open: the cow away, a_gang to its last frame
	{
		Msg(a_cow, 78, 0.0f);
		Activate(cow_wall, false);
		Msg(a_gang, 60, 4.0f);
	}

	void Fn430328() // closed: the cow back, a_gang to frame 0, s_ramp05 off
	{
		Msg(a_cow, 77, 0.0f);
		Activate(cow_wall, true);
		Msg(a_gang, 60, 0.0f);
		Activate(s_ramp05, false);
	}

	// ---- the cornfield sinks corn_sink_1..3 (0x430368 - 0x4309a4) ----
	int g_448bc0 = 0, g_448bc4 = 0, g_448bc8 = 0; // the crop circles' steps (large, medium, small)
	int g_441b18[5] = {100000, 200000, 300000, 400000, 500000};
	int g_441b48[5] = {200000, 400000, 800000, 800000, 800000};
	int g_441b78[5] = {50000, 75000, 100000, 125000, 150000};
	component_tag<TSound>* g_443cec[9] = {&wave65, &wave66, &wave67, &wave68, &wave65, &wave66, &wave67, &wave68,
	                                      &wave65};

	void ChoiceFloatersOff()
	{
		if (g_448a74)
		{
			FloaterRelease(g_448a74);
			FloaterRelease(g_448a78);
			FloaterRelease(g_448a7c);
		}
		g_448a74 = g_448a78 = g_448a7c = 0;
	}

	// 0x430368: the choice after a new ball: corn_sink_1 75,000, corn_sink_3 250,000, corn_sink_2 multiball (or the
	// extra ball) and 500,000; then the next mission, out of ship_exit_sink
	void CornChoice(TPinballComponent* comp)
	{
		auto t = Table();
		if (comp == corn_sink_1.GetComponent())
		{
			Play(wave17);
			ScoreHit(comp, 75000);
			Msg(v_lite65, 28, 0.0f);
		}
		else if (comp == corn_sink_2.GetComponent())
		{
			if (g_448a6c == 2)
			{
				Play(wave27);
				t->ExtraBalls = 1;
				Msg(v_lite65, 27, 0.0f);
			}
			else
			{
				Play(wave28);
				t->MultiballCount++;
				Msg(s_sink02, 67, -1.0f);
				if (BallSaveLeft() < 4.0f)
					BallSave(4.0f);
				Msg(v_lite65, 28, 0.0f);
			}
			ScoreHit(comp, 500000);
		}
		else if (comp == corn_sink_3.GetComponent())
		{
			Play(wave17);
			ScoreHit(comp, 250000);
			Msg(v_lite65, 28, 0.0f);
		}
		ChoiceFloatersOff();
		g_448a6c = 0;
		MissionCode(101, nullptr);
		Msg(ship_exit_sink, 67, -1.0f);
	}

	int CropCircle(int& step, const int* values, int textId, TPinballComponent* comp)
	{
		auto points = values[step];
		if (++step > 4)
			step = 4;
		char text[256];
		snprintf(text, sizeof text, Text(textId).c_str(), static_cast<long>(points * g_448a80));
		Box(4, text, Forever);
		return ScoreHit(comp, points);
	}

	// 0x430510 - Make Crop Circles: small (corn_sink_3), medium (corn_sink_2, its fourth the extra ball), large
	void CropCircles(TPinballComponent* comp)
	{
		auto t = Table();
		if (comp == corn_sink_3.GetComponent())
		{
			Play(wave47);
			CropCircle(g_448bc8, g_441b78, 3131, comp); // Small Crop Circle: %ld points
		}
		else if (comp == corn_sink_2.GetComponent())
		{
			Play(wave48);
			if (g_448bc4 < 3 || t->ExtraBalls)
				CropCircle(g_448bc4, g_441b48, 3130, comp); // Medium
			else
			{
				t->ExtraBalls = 1;
				Msg(v_lite65, 27, 0.0f);
				g_448bc4 = 3;
			}
		}
		else
		{
			Play(wave49);
			CropCircle(g_448bc0, g_441b18, 3129, comp); // Large
		}
		Msg(s_sink02, 67, -1.0f);
	}

	void BuzzNext() // 0x43079c - Take a Joy Ride: corn_sink_3 buzzes the next thing (texts 3218-3226), 50,000
	{
		Play(*g_443cec[g_448b14]);
		Emit(1, corn_sink_3.GetComponent(), Text(3218 + g_448b14), 5.0f);
		ScoreHit(corn_sink_3.GetComponent(), 50000);
		if (++g_448b14 > 8)
			g_448b14 = 0;
		Msg(s_sink02, 67, -1.0f);
	}

	// 0x430868: corn_sink_1 20,000, corn_sink_3 75,000; corn_sink_2 starts the mission (one ball), adds 15 s to a
	// running one, else 75,000 and the jackpot; out of ship_exit_sink after 2.43 s
	void CornSink(TPinballComponent* comp)
	{
		Play(wave17);
		if (comp == corn_sink_1.GetComponent())
			ScoreHit(comp, 20000);
		else if (comp == corn_sink_3.GetComponent())
			ScoreHit(comp, 75000);
		else if (comp == corn_sink_2.GetComponent())
		{
			if (g_448a70)
			{
				auto left = TimeLeft(g_448ad8);
				KillTimer(g_448ad8);
				g_448ad8 = timer::set(left + 15.0f, nullptr, MissionTimeUp);
			}
			else if (Table()->MultiballCount == 1)
				MissionCode(102, nullptr);
			else
			{
				ScoreHit(comp, 75000);
				AddJackpot(comp, 75000);
			}
		}
		Msg(ship_exit_sink, 67, 2.43f);
	}

	void ExtraBallCollect() // 0x43095c
	{
		Table()->ExtraBalls = 1;
		g_448bac = 0;
		Msg(v_lite65, 27, 0.0f);
		Msg(ship_exit_sink, 67, -1.0f);
	}

	// 0x4309a4 - corn_sink_1..3; a new ball offers the choice: 250,000 / 75,000 / multiball (the extra ball on the
	// last ball)
	void Rule_4309a4(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (g_448a6c)
				CornChoice(caller);
			else if (g_448a70 && g_44353c == 0)
				CropCircles(caller);
			else if (g_448a70 && g_44353c == 3)
			{
				if (caller == corn_sink_3.GetComponent())
					BuzzNext();
				else
					CornSink(caller);
			}
			else if (g_448bac && caller == corn_sink_2.GetComponent())
				ExtraBallCollect();
			else
				CornSink(caller);
		}
		else if (c == 1017)
		{
			ChoiceFloatersOff();
			Msg(v_lite66, 4, 0.0f);
			g_448a74 = EmitId(1, corn_sink_3.GetComponent(), 3264, Forever); // [ 250,000
			g_448a7c = EmitId(1, corn_sink_1.GetComponent(), 3263, Forever); // [ 75,000
			g_448a6c = 1;
			auto t = Table();
			if (t->BallCount == 1 && !t->ExtraBalls && !g_448bb0) // +0x155
			{
				g_448a6c = 2;
				Msg(v_lite65, 4, 0.0f);
				g_448a78 = EmitId(1, corn_sink_2.GetComponent(), 3109, Forever); // [Extra Ball
			}
			else
				g_448a78 = EmitId(1, corn_sink_2.GetComponent(), 3006, Forever); // [ Multiball
			g_448bc8 = g_448bc4 = g_448bc0 = 0;
		}
	}

	// ---- the bonus hold lights v_lite69..67 (0x430b74 - 0x430d50) ----
	int g_448bcc = 0;

	int HoldLit() // 0x430b74
	{
		int lit = 0;
		if (Msg(v_lite69, 2, 0.0f))
			lit++;
		if (Msg(v_lite68, 2, 0.0f))
			lit++;
		if (Msg(v_lite67, 2, 0.0f))
			lit++;
		return lit;
	}

	void HoldFade(int, void*) // 0x430bc8: every 25 s one goes out
	{
		auto lit = HoldLit();
		if (lit == 1)
			Msg(v_lite69, 28, 0.0f);
		else if (lit == 2)
			Msg(v_lite68, 28, 0.0f);
		else if (lit == 3)
			Msg(v_lite67, 28, 0.0f);
		g_448bcc = lit >= 2 ? timer::set(25.0f, nullptr, HoldFade) : 0;
	}

	void HoldHit(TPinballComponent* comp) // 0x430c48: the third holds the bonus
	{
		auto lit = HoldLit();
		if (lit == 0)
		{
			Play(wave29);
			Msg(v_lite69, 27, 0.0f);
		}
		else if (lit == 1)
		{
			Play(wave29);
			Msg(v_lite68, 27, 0.0f);
			BoxText(4, 3245, 5.0f); // Once More to Hold Bonus
		}
		else if (lit == 2)
		{
			Play(wave30);
			Msg(v_lite67, 27, 0.0f);
			g_448ac0 = 1;
			BoxText(4, 3111, 5.0f); // Bonus Held
		}
		else
			Play(wave29);
		KillTimer(g_448bcc);
		g_448bcc = timer::set(25.0f, nullptr, HoldFade);
		ScoreIndex(comp, lit);
	}

	void Rule_430d50(MessageCode code, TPinballComponent* caller) // the bonus hold ramp: FT2 88
	{
		auto c = static_cast<int>(code);
		if (c == 88)
			HoldHit(caller);
		else if (c == 1017)
		{
			KillTimer(g_448bcc);
			Msg(v_lite69, 28, 0.0f);
			Msg(v_lite68, 28, 0.0f);
			Msg(v_lite67, 28, 0.0f);
		}
	}

	void Rule_430dc4(MessageCode code, TPinballComponent*) // out of ship_exit_sink
	{
		if (static_cast<int>(code) == 76)
			Msg(ship_exit_sink, 67, -1.0f);
	}

	// ---- the spacecraft lock on s_ramp15 (0x430de4 - 0x43120c) ----
	int g_448bd4 = 0; // the lock lights' timer
	component_tag<TSound>* g_443d1c[5] = {&wave33, &wave34, &wave35, &wave36, &wave37};

	// 0x430de4: the landing - as many points as gear lowered, the cow's fate (texts 3113-3117); the lock opens; the
	// gear comes back from the sockets
	void Landing()
	{
		int lit = 0;
		for (auto light : g_443588)
			if (Msg(*light, 2, 0.0f))
				lit++;
		ScoreIndex(s_ramp15.GetComponent(), lit);
		BoxText(4, 3113 + lit, Forever);
		Play(*g_443d1c[lit]);
		Fn4302f0();
		int sockets[4];
		for (int i = 0; i < 4; i++)
			sockets[i] = Field(*g_443568[i]);
		for (int i = 0; i < 4; i++)
		{
			Field(*g_443578[i]) = sockets[i] ? 1 : 0;
			Msg(*g_443588[i], sockets[i] ? 27 : 28, 0.0f);
		}
		if (sockets[0] && sockets[1] && sockets[2] && sockets[3])
			Msg(v_lite83, 27, 0.0f);
		g_448ae4 = 1;
		g_448ab0 = 1;
	}

	void LockDecay(int, void*) // 0x430fe8: every 30 s the lock steps back
	{
		if (g_448ae4 == 2)
		{
			Msg(v_lite72, 28, 0.0f);
			g_448ae4 = 1;
		}
		else if (g_448ae4 == 3)
		{
			Msg(v_lite71, 28, 0.0f);
			g_448ae4 = 2;
		}
		else if (g_448ae4 == 4)
		{
			Msg(v_lite70, 28, 0.0f);
			g_448ae4 = 3;
		}
		g_448bd4 = g_448ae4 >= 1 && g_448ae4 <= 3 ? timer::set(30.0f, nullptr, LockDecay) : 0;
	}

	// 0x431088: a shot into the open lock: 75,000 / 150,000 / 300,000, then 600,000 and a 30 s ball save
	void LockShot()
	{
		switch (g_448ae4)
		{
		case 0:
			Box(4, "There has been a mistake...", Forever);
			break;
		case 1:
			Play(wave31);
			Msg(v_lite72, 27, 0.0f);
			ScoreHit(v_lite72.GetComponent(), 75000);
			break;
		case 2:
			Play(wave31);
			Msg(v_lite71, 27, 0.0f);
			ScoreHit(v_lite71.GetComponent(), 150000);
			break;
		case 3:
			Play(wave31);
			Msg(v_lite70, 27, 0.0f);
			ScoreHit(v_lite71.GetComponent(), 300000); // (at v_lite71 in the original)
			break;
		case 4:
			Play(wave32);
			BallSave(30.0f);
			ScoreHit(s_ramp15.GetComponent(), 600000);
			break;
		default:
			break;
		}
		KillTimer(g_448bd4);
		if (g_448ae4 >= 1 && g_448ae4 <= 4)
		{
			g_448bd4 = timer::set(30.0f, nullptr, LockDecay);
			if (++g_448ae4 > 4)
				g_448ae4 = 4;
		}
		else if (g_448ae4 > 4)
			g_448ae4 = 1;
	}

	// 0x43120c - s_ramp15 (FT2 88): with no mission the next is chosen; the Re-assemble release; in the Joy Ride
	// 25,000; else the landing or the lock
	void Rule_43120c(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 88)
		{
			if (!g_448a70)
			{
				if (g_44353c >= 0 && g_44353c <= 4)
					Msg(*g_443554[g_44353c], 28, 0.0f);
				MissionChoose();
			}
			else if (g_448b84)
			{
				ReassembleHit(c, caller);
				return;
			}
			else if (g_44353c == 3)
			{
				Play(wave31);
				ScoreHit(caller, 25000);
				return;
			}
			if (g_448ae4)
				LockShot();
			else
				Landing();
		}
		else if (c == 1017)
		{
			g_448b84 = 0;
			Fn430328();
			Msg(v_lite83, 28, 0.0f);
			g_448ae4 = 0;
			for (auto spot : g_443578)
				Field(*spot) = 0;
			for (auto light : g_443588)
				Msg(*light, 28, 0.0f);
			KillTimer(g_448bd4);
			Msg(v_lite72, 28, 0.0f);
			Msg(v_lite71, 28, 0.0f);
			Msg(v_lite70, 28, 0.0f);
		}
	}

	// ---- the extra ball lights v_lite77..79 (0x4313c0 - 0x43147c) ----
	int g_448bd8 = 0;

	int ExtraLit() // 0x4313c0
	{
		return (LightLit(v_lite77) ? 1 : 0) + (LightLit(v_lite78) ? 1 : 0) + (LightLit(v_lite79) ? 1 : 0);
	}

	void ExtraFade(int, void*) // 0x4313fc: every 20 s one goes out
	{
		auto lit = ExtraLit();
		if (lit == 1)
			Msg(v_lite79, 28, 0.0f);
		else if (lit == 2)
			Msg(v_lite78, 28, 0.0f);
		else if (lit == 3)
			Msg(v_lite77, 28, 0.0f);
		g_448bd8 = lit >= 2 ? timer::set(20.0f, nullptr, ExtraFade) : 0;
	}

	void ExtraHit(TPinballComponent* comp) // 0x43147c: the third lights the extra ball
	{
		auto lit = ExtraLit();
		if (lit == 0)
		{
			Play(wave38);
			Msg(v_lite79, 27, 0.0f);
		}
		else if (lit == 1)
		{
			Play(wave38);
			Msg(v_lite78, 27, 0.0f);
		}
		else if (lit == 2)
		{
			Play(wave39);
			Msg(v_lite77, 27, 0.0f);
			Msg(v_lite65, 27, 0.0f);
			Table()->ExtraBalls = 1;
		}
		else
			Play(wave38);
		KillTimer(g_448bd8);
		g_448bd8 = timer::set(20.0f, nullptr, ExtraFade);
		ScoreIndex(comp, lit);
	}

	// 0x431570 - Take a Joy Ride on s_ramp13: the next celebrity stop (texts 3236-3244), 50,000
	int g_448bdc = 0;

	void CelebrityNext()
	{
		Play(wave65);
		Emit(1, s_ramp13.GetComponent(), Text(3236 + g_448bdc), 5.0f);
		ScoreHit(s_ramp13.GetComponent(), 50000);
		if (++g_448bdc > 8)
			g_448bdc = 0;
	}

	// 0x431608 - s_ramp13: FT2 86 the loop diverter back; 88 it opens: the Re-assemble release, the Joy Ride's stop,
	// else the extra ball lights
	void Rule_431608(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 88)
		{
			Msg(loop_diverter, 60, 1.0f);
			if (g_448a70 && g_44353c == 4)
			{
				if (g_448b84)
					ReassembleHit(c, caller);
				return;
			}
			if (g_448a70 && g_44353c == 3)
				CelebrityNext();
			else
				ExtraHit(caller);
		}
		else if (c == 86)
			Msg(loop_diverter, 60, 0.0f);
		else if (c == 1017)
		{
			g_448bdc = 0;
			KillTimer(g_448bd8);
			KillTimer(g_448b8c);
			GroupMsg(loop_lights, 40, 0.0f);
			Msg(v_lite77, 28, 0.0f);
			Msg(v_lite78, 28, 0.0f);
			Msg(v_lite79, 28, 0.0f);
		}
	}

	void Rule_431730(MessageCode code, TPinballComponent*) // s_ramp05: the tilt closes the lock
	{
		if (static_cast<int>(code) == 1011)
			Fn430328();
	}

	void Rule_431754(MessageCode code, TPinballComponent* caller) // a_gang: at frame 4 (FT2 63) s_ramp05 opens
	{
		if (static_cast<int>(code) != 63)
			return;
		auto blocker = dynamic_cast<TBlocker*>(caller);
		if (blocker && blocker->Frame == 4) // +0x71
			Activate(s_ramp05, true);
	}

	TBall* BallAt(float x, float y) // the engine's 0x405884: the ball nearest the point
	{
		TBall* ball = nullptr;
		float best = 1e9f;
		for (auto b : Table()->BallList)
		{
			if (!b->ActiveFlag)
				continue;
			auto d = (b->Position.X - x) * (b->Position.X - x) + (b->Position.Y - y) * (b->Position.Y - y);
			if (d < best)
			{
				best = d;
				ball = b;
			}
		}
		return ball;
	}

	// 0x431780 - beamout01..04: their animation done (FT2 63), the ball at attribute 601 is set down; 4 s ball save
	void Rule_431780(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 63 || !caller)
			return;
		auto point = loader::query_float_attribute(caller->GroupIndex, 0, 601);
		if (!point)
			return;
		if (auto ball = BallAt(point[0], point[1]))
			ball->Position.Z = ball->Radius; // +0x15c
		if (BallSaveLeft() < 4.0f)
			BallSave(4.0f);
	}

	// ---- the sockets: lock four balls for a multiball (0x431808 - 0x431ad8) ----
	int g_448be0 = 0, g_448be4 = 0, g_448be8 = 0;
	component_tag_base* g_443d44[4] = {&beamout01, &beamout02, &beamout03, &beamout04};

	void SocketsRelease(int, void*) // 0x431808: every 5 s a socket beams its ball out
	{
		Play(wave21);
		auto& socket = *g_443568[g_448be0];
		auto& beam = *g_443d44[g_448be0];
		Field(socket) = 0;
		AnimMsg(socket, 119, -1.0f);
		AnimMsg(socket, 116, 6.0f);
		AnimMsg(beam, 119, -1.0f);
		AnimMsg(beam, 116, 6.0f);
		g_448be4 = ++g_448be0 < 4 ? timer::set(5.0f, nullptr, SocketsRelease) : 0;
	}

	// 0x4318cc: a ball into the next socket whose gear is down (100,000); the fourth starts the multiball. False
	// when the multiball started (the ball goes on).
	bool SocketCatch(TPinballComponent* comp)
	{
		ScoreHit(comp, 100000);
		if (g_448ae0 == 4)
		{
			for (auto spot : g_443578)
				Field(*spot) = 0;
			for (auto light : g_443588)
				Msg(*light, 28, 0.0f);
			Msg(v_lite83, 28, 0.0f);
			Msg(ship_exit_sink, 67, -1.0f);
			g_448be0 = 0;
			g_448be4 = timer::set(0.0f, nullptr, SocketsRelease);
			Table()->MultiballCount += 4;
			g_448ae0 = 0;
			return false;
		}
		int lit = 0;
		bool gear[4];
		for (int i = 0; i < 4; i++)
		{
			gear[i] = LightLit(*g_443588[i]);
			if (gear[i])
				lit++;
		}
		component_tag_base* socket = nullptr;
		for (int i = 0; i < 4 && !socket; i++)
			if (gear[i] && !Field(*g_443568[i]))
				socket = g_443568[i];
		if (!socket)
			return true;
		AnimMsg(*socket, 119, 2.0f);
		AnimMsg(*socket, 116, 2.0f);
		Field(*socket) = 1;
		g_448ae0++;
		if (lit <= g_448ae0 && g_448ae0 < 4)
			Msg(v_lite83, 28, 0.0f);
		return true;
	}

	// 0x431ad8 - s_sink01: with the lock lit and one ball, the socket; else 50,000, every third the bumpers up,
	// and the space elevator
	void Rule_431ad8(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (LightLit(v_lite83) && Table()->MultiballCount == 1 && !g_448be4)
			{
				Play(wave19);
				if (SocketCatch(caller))
				{
					Table()->MultiballCount--;
					g_448b1c = 1;
					Msg(plunger, 1019, 0.1f);
				}
				return;
			}
			Play(wave20);
			ScoreHit(caller, 50000);
			if (++g_448be8 == 3)
			{
				Play(wave22);
				if (++g_448b5c > 4)
					g_448b5c = 4;
				g_448be8 = 0;
			}
			SpaceElevator();
		}
		else if (c == 1017)
		{
			timer::kill(SocketsRelease);
			g_448be4 = 0;
			g_448be8 = 0;
		}
	}

	// ---- s_sink02: trade an artifact, or extend / cancel the mission (0x431bec - 0x432034) ----
	int g_448bec = 0, g_448bf0 = 0, g_448bf4 = 0, g_448bf8 = 0, g_448bfc = 0, g_448c00 = 0, g_448c04 = 0;

	void Trade(TPinballComponent* flipper);  // 0x431e3c
	void Extend(TPinballComponent* flipper); // 0x431f84

	void TradeTimeUp(int, void*) // 0x431bec: no answer is no
	{
		g_448bfc = 0;
		Trade(flpr01.GetComponent());
	}

	void ExtendTimeUp(int, void*) // 0x431c08
	{
		g_448c00 = 0;
		Extend(flpr01.GetComponent());
	}

	void Rule_431c24(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			if (g_448a70)
			{
				if (g_44353c == 4)
				{
					ReassembleHit(c, caller);
					return;
				}
				BoxText(4, 3258, Forever); // Extend Mission (right flipper) or Cancel Mission (left flipper)
				g_448bf4 = 1;
				g_448c00 = timer::set(10.0f, nullptr, ExtendTimeUp);
				return;
			}
			Play(wave23);
			g_448bf0 = Rand() % 80;
			char text[512];
			snprintf(text, sizeof text, Text(3007).c_str(), Text(3008 + g_448bf0).c_str()); // Trade Alien Artifact for %s?
			Box(4, text, Forever);
			g_448bec = 1;
			g_448bfc = timer::set(10.0f, nullptr, TradeTimeUp);
			return;
		}
		if (c == 1011 || c == 1026)
		{
			if (g_448bf4 || g_448bec)
				Msg(s_sink02, 67, -1.0f);
		}
		else if (c != 1017)
			return;
		g_448bf4 = 0;
		g_448bec = 0;
		g_448bf8 = 0;
		KillTimer(g_448c00);
		KillTimer(g_448bfc);
	}

	// 0x431e3c: the first 40 artifacts are worth trading (50,000 + 1,000 each), the rest are junk (10,000 + 1,000
	// each): the right flipper trades (out of ship_exit_sink), the left keeps it; a bad choice is half
	void Trade(TPinballComponent* flipper)
	{
		bool good = g_448bf0 < 40;
		int points = good ? g_448bf0 * 1000 + 50000 : g_448bf0 * 1000 + 10000;
		bool yes = false;
		if (flipper == flpr02.GetComponent())
		{
			Play(wave25);
			yes = true;
		}
		else if (flipper == flpr01.GetComponent())
			Play(wave24);
		ScoreHit(s_sink02.GetComponent(), good == yes ? points : points / 2);
		if (yes)
		{
			g_448bf8++;
			g_448ab8++;
			Msg(ship_exit_sink, 67, -1.0f);
		}
		else
			Msg(s_sink02, 67, -1.0f);
		Box(4, "", 0.0f);
		g_448bec = 0;
		KillTimer(g_448bfc);
	}

	void Extend(TPinballComponent* flipper) // 0x431f84: right 15 s more, left the mission off
	{
		if (flipper == flpr02.GetComponent())
		{
			auto left = TimeLeft(g_448ad8) + 15.0f;
			KillTimer(g_448ad8);
			g_448ad8 = timer::set(left, nullptr, MissionTimeUp);
		}
		else if (flipper == flpr01.GetComponent())
		{
			MissionStop();
			MissionChoose();
		}
		Box(4, "", Forever);
		g_448bf4 = 0;
		Msg(s_sink02, 67, -1.0f);
		KillTimer(g_448c00);
	}

	void Rule_432030(MessageCode code, TPinballComponent* caller) // flpr01 / flpr02: FT2 1, pressed
	{
		if (static_cast<int>(code) != 1)
			return;
		KillTimer(g_448c04);
		if (g_448bec)
			Trade(caller);
		else if (g_448bf4)
			Extend(caller);
		else if (g_448bb4)
			StunShoot();
	}

	// ---- the end of a ball (0x43208c - 0x432658) ----
	struct PlayerState // 0x448c08, 0x44 bytes a player
	{
		int Done[5];     // missions done
		int Sarc;        // the carry stage
		int Held;        // the held bonus
		int Lock;        // the lock
		int LockLit;     // v_lite83
		int Sockets[4];
		int Spots[4];
	};
	PlayerState Players[4] = {};
	int g_448bd0 = 0; // the held bonus

	void SavePlayer(int player) // 0x43257c
	{
		auto& p = Players[player];
		for (int i = 0; i < 5; i++)
			p.Done[i] = g_448ac4[i];
		p.Sarc = g_448b54;
		p.Held = g_448bd0;
		p.Lock = g_448ae4;
		p.LockLit = LightLit(v_lite83);
		for (int i = 0; i < 4; i++)
		{
			p.Sockets[i] = Field(*g_443568[i]);
			p.Spots[i] = Field(*g_443578[i]);
		}
	}

	void RestorePlayer(int player) // 0x432658
	{
		auto& p = Players[player];
		for (int i = 0; i < 5; i++)
		{
			g_448ac4[i] = p.Done[i];
			Msg(*g_443554[i], p.Done[i] ? 27 : 28, 0.0f);
		}
		g_448b54 = p.Sarc;
		for (int i = 0; i < 8; i++)
			Msg(*g_443998[i], i < g_448b54 ? 27 : 28, 0.0f);
		g_448bd0 = p.Held;
		g_448ae4 = p.Lock;
		Msg(v_lite83, p.LockLit ? 27 : 28, 0.0f);
		g_448ae0 = 0;
		for (int i = 0; i < 4; i++)
		{
			auto& socket = *g_443568[i];
			if (p.Sockets[i])
			{
				AnimMsg(socket, 119, 2.0f);
				AnimMsg(socket, 116, 2.0f);
				Field(socket) = 1;
				g_448ae0++;
			}
			else
			{
				AnimMsg(socket, 119, -1.0f);
				AnimMsg(socket, 117, -1.0f);
				Field(socket) = 0;
			}
			Field(*g_443578[i]) = p.Spots[i] == 1 ? 1 : 0;
			Msg(*g_443588[i], p.Spots[i] == 1 ? 27 : 28, 0.0f);
		}
	}

	void NewGameState() // 0x432350
	{
		for (auto& p : Players)
			p = PlayerState{};
		MissionsClear();
		for (auto& d : g_448ac4)
			d = 0;
		g_448b54 = 0;
		g_448bd0 = 0;
		for (auto light : g_443554)
			Msg(*light, 28, 0.0f);
		for (auto light : g_443998)
			Msg(*light, 28, 0.0f);
		for (int i = 0; i < 4; i++)
		{
			AnimMsg(*g_443568[i], 119, -1.0f);
			AnimMsg(*g_443568[i], 117, -1.0f);
			Field(*g_443568[i]) = 0;
			Field(*g_443578[i]) = 0;
			Msg(*g_443588[i], 28, 0.0f);
		}
		Msg(v_lite83, 28, 0.0f);
		Fn430328();
		g_448ae4 = 0;
		g_448ae0 = 0;
	}

	void ShowBallCount(int left) // the engine's 0x421efc (pbctrl): balls left, "Ball n" in box 1, game over
	{
		auto t = Table();
		t->ChangeBallCount(left);
		if (left < 1)
			Box(1, "", Forever);
		else
		{
			char text[64];
			snprintf(text, sizeof text, Text(2042).c_str(), static_cast<long>(t->MaxBallCount + 1 - left));
			Box(1, text, Forever);
		}
		if (t->CurrentPlayer + 1 == t->PlayerCount && t->BallCount == 0)
		{
			t->Message(MessageCode::GameOver, 0.0f);
			if (pb::InfoTextBox)
				pb::InfoTextBox->Display(pb::get_rc_string(Msg::STRING135), -1.0);
			pb::chk_highscore();
		}
	}

	void NextBall() // 0x43208c
	{
		auto t = Table();
		ShowBallCount(t->BallCount - 1);
		if (t->CurrentPlayer + 1 == t->PlayerCount && t->BallCount == 0)
		{
			PlayMusic(Music[6]);
			return;
		}
		auto from = t->CurrentPlayer;
		SavePlayer(from);
		t->Message(MessageCode::SwitchToNextPlayer, 0.0f); // FT2 1023 (the parts' fields swap with it: 0x42c580)
		RestorePlayer(t->CurrentPlayer);
	}

	// 0x432110: the bonus - 200,000 a mission, 100,000 for a landing, 20,000 an abductee, 10,000 an artifact,
	// 100,000 an encasement, and the held bonus; shown over the drain
	void Bonus(TPinballComponent* comp)
	{
		auto t = Table();
		int missions = g_448aac * 200000, landed = g_448ab0 ? 100000 : 0, abductees = g_448ab4 * 20000,
		    artifacts = g_448ab8 * 10000, encased = g_448abc * 100000;
		int total = missions + landed + abductees + artifacts + encased;
		AddScore(total + g_448bd0);
		std::string text;
		char line[256];
		auto add = [&](int id, long value)
		{
			snprintf(line, sizeof line, Text(id).c_str(), value);
			text += line;
		};
		add(3121, missions);
		add(3122, landed);
		add(3123, abductees);
		add(3124, artifacts);
		add(3125, encased);
		add(3283, g_448bd0);
		add(3291, total + g_448bd0);
		if (t->PlayerCount > 1)
		{
			snprintf(line, sizeof line, Text(3292).c_str(), static_cast<long>(t->CurrentPlayer + 1),
			         static_cast<long>(t->CurScore));
			text += line;
		}
		if (!text.empty())
			Emit(1, comp, text, 5.0f);
		g_448bd0 = g_448ac0 ? total : 0;
		MissionsClear();
	}

	// ---- the drain (0x43289c) ----
	int g_443ddc = 1; // the next ball is the rules' own (no feed timer)

	void Rule_43289c(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		auto t = Table();
		if (c == 76)
		{
			if (t->TiltLockFlag && t->MultiballCount)
				return;
			if (t->MultiballCount || g_448be4)
				return;
			if (g_448aa4 || g_448aa8) // the ball save
			{
				g_443ddc = 1;
				g_448b1c = 1;
				Msg(plunger, 1019, 0.0f);
				return;
			}
			if (t->ExtraBalls)
			{
				t->ExtraBalls = 0;
				Msg(v_lite65, 28, 0.0f);
				g_448bb0 = 1;
				BoxText(8, 3290, Forever); // Extra Ball
				MissionDone();
				MissionChoose();
				Bonus(caller);
				g_443ddc = 1;
				Msg(plunger, 1016, 0.0f);
				Rule_4309a4(static_cast<MessageCode>(1017), caller);
				return;
			}
			g_448bb0 = 0;
			Box(8, "", Forever);
			MissionDone();
			Bonus(caller);
			NextBall();
			t->Message(MessageCode::ClearTiltLock, 0.0f); // FT2 1012
		}
		else if (c == 72) // the drain's timer: the next ball
		{
			if (!g_443ddc)
			{
				if (t->BallCount)
					Msg(plunger, 1017, 0.96f);
			}
			else
				g_443ddc = 0;
		}
		else if (c == 1017)
		{
			g_443ddc = 0;
			KillTimer(g_448c04);
		}
	}

	// ---- the rule table (0x442dd8) ----
	using RuleFn = void (*)(MessageCode, TPinballComponent*);

	struct RuleEntry
	{
		component_tag_base* Tag;
		RuleFn Fn;
	};

	RuleEntry Rules[] = {
		{&drain, Rule_43289c}, {&plunger, Rule_4300ac}, {&s_onew01, Rule_42d7e0}, {&s_onew02, Rule_42d834},
		{&s_kout01, Rule_42dcac}, {&ship_exit_sink, Rule_430dc4}, {&ship_exit_sink_backup, Rule_430dc4},
		{&a_bmpr01, Rule_42dd74}, {&a_bmpr02, Rule_42dd74}, {&a_bmpr03, Rule_42dd74}, {&a_bmpr04, Rule_42dd74},
		{&a_rebo02, Rule_42ded4}, {&a_rebo01, Rule_42ded4}, {&a_drop07, Rule_42eabc}, {&a_drop06, Rule_42eabc},
		{&a_drop05, Rule_42eabc}, {&a_drop01, Rule_42ed5c}, {&a_drop02, Rule_42ed5c}, {&a_drop09, Rule_42f19c},
		{&a_drop10, Rule_42f19c}, {&a_drop11, Rule_42f19c}, {&a_drop12, Rule_42f19c}, {&a_drop13, Rule_42f19c},
		{&a_drop14, Rule_42f19c}, {&a_roll01, Rule_42f848}, {&a_roll05, Rule_42f848}, {&a_roll02, Rule_42f848},
		{&a_roll03, Rule_42f848}, {&a_roll04, Rule_42f848}, {&a_spot04, Rule_42fb24}, {&a_spot03, Rule_42fb24},
		{&a_spot02, Rule_42fb24}, {&a_spot01, Rule_42fb24}, {&a_spot05, Rule_42fc60}, {&a_spot06, Rule_42fc60},
		{&a_spnr01, Rule_42fd70}, {&s_sink01, Rule_431ad8}, {&s_sink02, Rule_431c24}, {&corn_sink_1, Rule_4309a4},
		{&corn_sink_2, Rule_4309a4}, {&corn_sink_3, Rule_4309a4}, {&s_ramp01, Rule_430d50}, {&a_gang, Rule_431754},
		{&flpr01, Rule_432030}, {&flpr02, Rule_432030}, {&s_ramp15, Rule_43120c},
		{&power_reserve_intake, Rule_42ef54}, {&power_reserve_outlet, Rule_42ef54}, {&s_mag01, Rule_42fea0},
		{&a_bigfoot01, Rule_42f74c}, {&a_bigfoot02, Rule_42f74c}, {&a_bigfoot03, Rule_42f74c},
		{&a_bigfoot04, Rule_42f74c}, {&a_bigfoot05, Rule_42f74c}, {&a_bigfoot06, Rule_42f74c},
		{&s_ramp05, Rule_431730}, {&beamout01, Rule_431780}, {&beamout02, Rule_431780}, {&beamout03, Rule_431780},
		{&beamout04, Rule_431780}, {&s_ramp13, Rule_431608}, {&a_gate01, Rule_42d784}, {&a_cow, Rule_43007c},
	};
	static_assert(sizeof Rules / sizeof Rules[0] == 63, "the original table has 63 entries");

	std::unordered_map<TPinballComponent*, RuleFn> RuleOf;

	// 0x42c6ac: a part's message to its rule; a hit while the next mission waits picks it first (0x42c5d4)
	void RuleCall(int code, TPinballComponent* comp)
	{
		if (!comp)
			return;
		if (g_448a6c)
			ChooseOnHit(code, comp);
		auto rule = RuleOf.find(comp);
		if (rule != RuleOf.end())
			rule->second(static_cast<MessageCode>(code), comp);
	}

	// 0x42c8ac: the table's messages
	void TableRules(int code)
	{
		auto t = Table();
		switch (code)
		{
		case 1011: // tilt
			GroupMsg(all_lights, 28, 0.0f);
			BoxText(4, 3128, Forever); // TILT!
			BallSave(0.0f);
			Rule_431c24(static_cast<MessageCode>(1011), nullptr);
			Rule_431730(static_cast<MessageCode>(1011), nullptr);
			break;
		case 1014: // a new game: every player's jackpot 1,000,000
			for (int i = 0; i < t->PlayerCount; i++)
				t->PlayerScores[i].JackpotScore = 1000000;
			t->JackpotScore = 1000000;
			AddJackpot(nullptr, 0);
			MissionStop();
			Box(5, "", Forever);
			Box(4, "", Forever);
			NewGameState(); // 0x42c53c
			break;
		case 1017: // a new ball: every rule hears it once
		{
			Box(5, "", Forever);
			Box(4, "", Forever);
			RuleFn last = nullptr;
			for (auto& entry : Rules)
			{
				if (entry.Tag == &plunger || entry.Fn == last)
					continue;
				last = entry.Fn;
				entry.Fn(static_cast<MessageCode>(1017), entry.Tag->GetComponent());
			}
			break;
		}
		default:
			break;
		}
	}

	// This engine's messages to the rules in Full Tilt 2 numbers (as ft2_hero.cpp)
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

	void AnimationArrived(TFT2Animation* animation)
	{
		RuleCall(63, animation);
	}
}

bool ft2_alien_rules::Wanted()
{
	return !getenv("FT2_ALIEN_OLD"); // FT2_ALIEN_OLD=1: the earlier re-created rules (ft2_alien.cpp) instead
}

bool ft2_alien_rules::WantedHere()
{
	if (!Wanted())
		return false;
	std::string t = pb::TableFile;
	auto slash = t.find_last_of("/\\");
	if (slash != std::string::npos)
		t = t.substr(slash + 1);
	for (auto& ch : t)
		ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
	return t == "ALIEN.DAT";
}

bool ft2_alien_rules::Link(TPinballTable* table)
{
	Clear();
	int missing = 0;
	std::string names;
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
			names += std::string(" ") + (tag->Name ? tag->Name : "?");
		}
	}
	if (missing)
		ftlog::Line("Alien Daze rules: " + std::to_string(missing) + " parts not on the table:" + names);
	for (auto& entry : Rules)
		if (auto comp = entry.Tag->GetComponent())
			RuleOf[comp] = entry.Fn;
	TagFields.clear();
	TRamp::Ft1Events = true;
	TFT2Animation::Ft2Arrived = AnimationArrived;
	Active = true;
	return true;
}

void ft2_alien_rules::Clear()
{
	if (!Active)
		return;
	Active = false;
	RuleOf.clear();
	TRamp::Ft1Events = false;
	TFT2Animation::Ft2Arrived = nullptr;
}

bool ft2_alien_rules::Handle(MessageCode code, TPinballComponent* cmp)
{
	if (!Active)
		return false;
	RuleCall(ToFt2(code, cmp), cmp);
	return true;
}

bool ft2_alien_rules::TableHandler(MessageCode code)
{
	if (!Active)
		return false;
	if (code == MessageCode::NewGame)
		TableRules(1014);
	else if (code == MessageCode::SetTiltLock)
		TableRules(1011);
	else if (code == MessageCode::Reset)
		g_448a80 = 1;
	return true;
}

void ft2_alien_rules::Event(int event)
{
	if (Active && !pb::IsDemo())
		Notice(event);
}
