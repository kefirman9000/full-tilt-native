// Mad Scientist rules, translated from mad.exe mad\src\control.cpp (see ft2_mad_rules.h).
//
// Conventions as ft2_hero.cpp / ft2_alien_rules.cpp: each function carries its original address, data globals keep
// their address in their name, messages are written in Full Tilt 2 numbers through Msg() (ft2/ft1_engine.md).
// Translated: 0x42c500 - 0x433250, every function.

#include "pch.h"
#include <algorithm>
#include <unordered_map>
#include "ft2_mad_rules.h"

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
#include "TBlocker.h"
#include "TCollisionComponent.h"
#include "TFlagSpinner.h"
#include "TKickout.h"
#include "TLight.h"
#include "TBumper.h"
#include "TLightGroup.h"
#include "TPinballComponent.h"
#include "TPinballTable.h"
#include "TRamp.h"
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

	// ---- the parts (rule table 0x442dd8 and tag list 0x4431c8) ----
#define M_TAG(type, name) component_tag<type> name{#name}; TagReg reg_##name{&name};
#include "ft2_mad_parts.inc"
#undef M_TAG

	TPinballTable* Table() { return control::TableG; } // 0x441d1c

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
		case 69: return MessageCode::Ft2KickoutDrop; // to a kickout (mad.exe 0x41d80a)
		default:
			if (code < 30 || code >= 1000)
				return static_cast<MessageCode>(code);
			ftlog::Line("Mad Scientist rules: FT2 message " + std::to_string(code) + " not mapped yet");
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
			sound.Component->Play(nullptr, "ft2_mad_rules");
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

	TBall* CollisionBall() { return ft2_control::CollidingBall; } // 0x43fc28: the ball of the collision

	void SetEjectTag(int tag) // the engine's 0x4401f8: the tag the next sink eject gives its ball
	{
		TSink::Ft2NextEjectTag = tag;
	}

	// ---- the score (0x42d41c add_score; the table's 0x421df4 multiplies by +0x12d) ----
	int Multiplier = 1;                    // table +0x12d
	int g_444efc = 0;                      // no scoring (the attract mode)
	TPinballComponent* g_44a7f0 = nullptr; // the part that scored last
	void RuleCall(int code, TPinballComponent* comp); // 0x42d4ec

	int TableAddScore(int points) // 0x421df4
	{
		auto t = Table();
		auto added = points * Multiplier + t->ScoreAdded;
		if (t->JackpotScoreFlag)
			t->JackpotScore = std::min(t->JackpotScore + points, 10000000);
		if (t->BonusScoreFlag)
			t->BonusScore = std::min(t->BonusScore + points, 5000000);
		t->CurScore += added;
		if (t->CurScore > 1000000000)
		{
			t->CurScore -= 1000000000;
			t->CurScoreE9++;
		}
		score::set(t->CurScoreStruct, t->CurScore);
		return added;
	}

	int ScoreHit(TPinballComponent* comp, int points) // 0x42d41c
	{
		if (g_444efc)
			return 0;
		if (comp != g_44a7f0)
		{
			if (g_44a7f0)
				RuleCall(79, g_44a7f0); // the last hit moved on
			g_44a7f0 = comp;
		}
		auto added = TableAddScore(points);
		if (comp)
			ft2_floaters::EmitScore(comp, added); // 0x4018ec, 0.4 s
		return added;
	}

	// 0x42d484: every `every` calls the value goes up by `add` (to `max`); the value before
	int StepValue(int& value, int& count, int add, int every, int max)
	{
		auto old = value;
		if (++count >= every)
		{
			value = std::min(value + add, max);
			count = 0;
		}
		return old;
	}

	bool PartBusy(component_tag_base& tag) // 0x42d4b4: a light on, timed or flashing
	{
		auto light = dynamic_cast<TLight*>(tag.GetComponent());
		return light && light->light_on();
	}

	int Emit(TPinballComponent* comp, const std::string& text, float seconds) // 0x401854 (style 1)
	{
		return ft2_floaters::EmitText(1, comp, text.c_str(), 0, 0, seconds);
	}

	int EmitId(TPinballComponent* comp, int textId, float seconds) // 0x401874 (style 1)
	{
		return ft2_floaters::EmitTextId(1, comp, textId, 0, 0, seconds);
	}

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

	// ---- light sequences (0x42c644 - 0x42cbd8; set up by 0x4332d4) ----
	// {lights, count, current (+8, -1 none), step time (+0xc), timer (+0x10), mode (+0x14), stop (+0x18),
	// back (+0x1c)}
	struct LightSeq
	{
		std::vector<component_tag_base*> Lights;
		float Delay;
		int Current = 0;
		int Timer = 0;
		int Mode = 0;
		int StopFlag = 0;
		int Back = 0;
		LightSeq(std::vector<component_tag_base*> lights, float delay) : Lights(std::move(lights)), Delay(delay) {}
		int Count() const { return static_cast<int>(Lights.size()); }
		void On(int i) { Msg(*Lights[i], 17, 1.0f); }
		void Off(int i) { Msg(*Lights[i], 17, 0.0f); }
	};

	void SeqKillTimer(LightSeq& s)
	{
		if (s.Timer)
			timer::kill(s.Timer);
		s.Timer = 0;
	}

	void SeqFirst(LightSeq& s) // 0x42c644
	{
		for (int i = 0; i < s.Count(); i++)
			s.Off(i);
		s.Current = 0;
		s.On(0);
		SeqKillTimer(s);
	}

	void SeqOff(LightSeq& s) // 0x42c6a0
	{
		for (int i = 0; i < s.Count(); i++)
			s.Off(i);
		s.Current = -1;
		SeqKillTimer(s);
	}

	void SeqShow(LightSeq& s, int n) // 0x42c6e4
	{
		s.Current = n;
		for (int i = 0; i < s.Count(); i++)
			if (i == n)
				s.On(i);
			else
				s.Off(i);
	}

	void SeqStop(LightSeq& s) // 0x42c734
	{
		SeqKillTimer(s);
	}

	// The step for each mode; false when the run is over
	bool SeqStep(LightSeq& s)
	{
		if (s.Current == -1)
			return false; // the original asserts
		auto last = s.Count() - 1;
		switch (s.Mode)
		{
		case 0: // 0x42c788: forward, back to the first at the end and stop
			if (s.Current == last)
			{
				s.Off(s.Current);
				s.Current = 0;
				s.On(0);
				return false;
			}
			break;
		case 1: // 0x42c82c: forward, stop at the end
			if (s.Current == last)
				return false;
			break;
		case 5: // 0x42c89c: forward, the last off at the end
			if (s.Current == last)
			{
				s.Off(s.Current);
				return false;
			}
			break;
		case 2: // 0x42c924: back, all off at the first
			if (s.Current == 0)
			{
				s.Off(0);
				s.Current = -1;
				return false;
			}
			s.Off(s.Current);
			s.Current--;
			s.On(s.Current);
			return true;
		case 3: // 0x42c9b0: back, stop at the first
			if (s.Current == 0)
				return false;
			s.Off(s.Current);
			s.Current--;
			s.On(s.Current);
			return true;
		case 4: // 0x42ca1c: round and round until told to stop (0x42cba8), then the first
			if (s.StopFlag)
			{
				s.Off(s.Current);
				s.Current = 0;
				return false;
			}
			if (s.Current == last)
			{
				s.Off(s.Current);
				s.Current = 0;
				s.On(0);
				return true;
			}
			break;
		case 6: // 0x42cae8: up to 24 and between 20 and 24, back down to 1 once told (0x42cb98)
		{
			bool done = false;
			int next;
			if (s.Current < 20)
			{
				if (!s.Back)
					next = s.Current + 1;
				else
				{
					next = s.Current - 1;
					if (next <= 0)
						done = true;
				}
			}
			else if (s.Current < 24)
				next = s.Current + 1;
			else
				next = s.Back ? 19 : 20;
			s.Off(s.Current);
			s.Current = next;
			s.On(next);
			return !done;
		}
		default:
			return false;
		}
		s.Off(s.Current);
		s.Current++;
		s.On(s.Current);
		return true;
	}

	void SeqTick(int, void* arg) // 0x42cbd8
	{
		auto& s = *static_cast<LightSeq*>(arg);
		s.Timer = 0;
		if (SeqStep(s))
			s.Timer = timer::set(s.Delay, &s, SeqTick);
	}

	void SeqRun(LightSeq& s, int mode) // 0x42c750
	{
		s.Mode = mode;
		s.StopFlag = 0;
		s.Back = 0;
		SeqKillTimer(s);
		SeqTick(0, &s);
	}

	void SeqBack(LightSeq& s) // 0x42cb98
	{
		s.Back = 1;
	}

	void SeqStopLoop(LightSeq& s) // 0x42cba8 (mode 4 only)
	{
		if (s.Mode == 4)
			s.StopFlag = 1;
	}

	LightSeq Seq4447ac{{&pod01a, &pod01b, &pod01c, &pod01d, &pod01e, &pod01f}, 0.15f};
	LightSeq Seq4447cc{{&pod02a, &pod02b, &pod02c, &pod02d, &pod02e, &pod02f}, 0.15f};
	LightSeq Seq444c74{{&body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c, &body01b, &body01c, &body01d, &body01e, &body01d, &body01c}, 0.15f};
	LightSeq Seq444c94{{&body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c, &body02b, &body02c, &body02d, &body02e, &body02d, &body02c}, 0.15f};
	LightSeq Seq444cb4{{&body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c, &body03b, &body03c, &body03d, &body03e, &body03d, &body03c}, 0.15f};
	LightSeq Seq444cd4{{&body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c, &body04b, &body04c, &body04d, &body04e, &body04d, &body04c}, 0.15f};
	LightSeq Seq444cf4{{&body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c, &body05b, &body05c, &body05d, &body05e, &body05d, &body05c}, 0.15f};
	LightSeq Seq444d14{{&body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c, &body06b, &body06c, &body06d, &body06e, &body06d, &body06c}, 0.15f};
	LightSeq Seq444d58{{&chain01c, &chain01b, &chain01a}, 1.0f};
	LightSeq Seq444d78{{&chain02c, &chain02b, &chain02a}, 1.0f};
	LightSeq Seq444d98{{&chain03c, &chain03b, &chain03a}, 1.0f};
	LightSeq Seq444ddc{{&pool09, &pool08, &pool07, &pool06, &pool05, &pool04, &pool03, &pool02, &pool01}, 0.1f};
	LightSeq Seq444e14{{&bug01, &bug04}, 0.25f};
	LightSeq Seq444e34{{&bug02, &bug05}, 0.25f};
	LightSeq Seq444e54{{&bug03, &bug06}, 0.25f};
	LightSeq Seq444ed8{{&bubbling_01, &bubbling_02, &bubbling_03, &bubbling_04, &bubbling_05, &bubbling_06, &bubbling_07, &bubbling_08, &bubbling_09, &bubbling_10, &bubbling_11, &bubbling_12, &bubbling_13, &bubbling_14, &bubbling_15, &bubbling_16, &bubbling_17, &bubbling_18, &bubbling_19, &bubbling_20, &bubbling_21, &bubbling_22, &bubbling_23, &bubbling_24, &bubbling_25}, 0.064f};
	LightSeq Seq444fe0{{&plasma_a_01, &plasma_a_02, &plasma_a_03, &plasma_a_04, &plasma_a_05}, 0.25f};
	LightSeq Seq445000{{&plasma_b_01, &plasma_b_02, &plasma_b_03, &plasma_b_04, &plasma_b_05}, 0.25f};
	LightSeq Seq445020{{&plasma_d_01, &plasma_d_02, &plasma_d_03, &plasma_d_04, &plasma_d_05}, 0.25f};
	LightSeq Seq4450ac{{&lightning_01, &lightning_02, &lightning_03, &lightning_04, &lightning_05}, 0.1f};
	LightSeq Seq445294{{&flask_mixing_01, &flask_mixing_02, &flask_mixing_03, &flask_mixing_04, &flask_mixing_05, &flask_mixing_06, &flask_mixing_07, &flask_mixing_08, &flask_mixing_09, &flask_mixing_10, &flask_mixing_11, &flask_mixing_12, &flask_mixing_13, &flask_mixing_14, &flask_mixing_15, &flask_mixing_16}, 0.05f};

	// ---- the per-player block (0x44a984, 0x64 bytes; 0x42ceb8 / 0x42cf14) ----
	struct PlayerState
	{
		int Diverter;        // +0x00
		int Flask[4];        // +0x04
		int MobDone;         // +0x14
		int GraveDone;       // +0x18
		int Parts[6];        // +0x1c
		int s34;             // +0x34
		int s38;             // +0x38 (3)
		int s3c, s40, s44;   // +0x3c ... (+0x44 the brain's IQ)
		int s48, s4c;        // +0x48, +0x4c (-1)
		int s50;             // +0x50 (1)
		int s54;             // +0x54
		int Jackpot;         // +0x58 (1,000,000)
		int Held;            // +0x5c
		int Experiment;      // +0x60
	};
	PlayerState St{};        // 0x44a984
	PlayerState Saved[4]{};

	void ClearBall(PlayerState& p) // 0x42ceb8: the experiments' progress
	{
		p.MobDone = 0;
		p.GraveDone = 0;
		for (auto& part : p.Parts)
			part = 0;
		p.s34 = 0;
		p.s38 = 3;
		p.s3c = p.s40 = p.s44 = 0;
		p.s48 = p.s4c = -1;
		p.s50 = 1;
		p.s54 = 0;
	}

	void ClearPlayer(PlayerState& p) // 0x42cf14
	{
		p.Diverter = 1;
		ClearBall(p);
		for (auto& f : p.Flask)
			f = 0;
		p.Jackpot = 1000000;
		p.Held = 0;
		p.Experiment = 0;
	}

	// ---- 0x42cc9c - 0x42cea8: the sequences' own starts ----
	int g_4447ec = 0, g_4447f0 = 0;

	void PodsFirst() // 0x42cc9c
	{
		SeqFirst(Seq4447ac);
		SeqFirst(Seq4447cc);
		g_4447ec = 0;
		g_4447f0 = 0;
	}

	void PodRun(LightSeq& s, int& on) // 0x42ccc8
	{
		if (!on)
		{
			SeqRun(s, 1);
			on = 1;
		}
	}

	void PodBack(LightSeq& s, int& on) // 0x42ccec
	{
		if (on)
		{
			SeqRun(s, 3);
			on = 0;
		}
	}

	void BodiesOff() // 0x42cd10
	{
		for (auto s : {&Seq444c74, &Seq444c94, &Seq444cb4, &Seq444cd4, &Seq444cf4, &Seq444d14})
			SeqOff(*s);
	}

	void ChainsFirst() // 0x42cd58
	{
		SeqFirst(Seq444d58);
		SeqFirst(Seq444d78);
		SeqFirst(Seq444d98);
	}

	void ChainsRun() // 0x42cd80
	{
		SeqRun(Seq444d58, 1);
		SeqRun(Seq444d78, 1);
		SeqRun(Seq444d98, 1);
	}

	void PoolFirst() { SeqFirst(Seq444ddc); }  // 0x42cdb4
	void PoolRun() { SeqRun(Seq444ddc, 0); }   // 0x42cdc4

	void PoolDrain() // 0x42cdd8
	{
		SeqShow(Seq444ddc, 8);
		SeqRun(Seq444ddc, 3);
	}

	void BugsFirst() // 0x42cdfc
	{
		SeqFirst(Seq444e14);
		SeqFirst(Seq444e34);
		SeqFirst(Seq444e54);
	}

	void BugHit(TPinballComponent* bumper) // 0x42ce24
	{
		LightSeq* s = nullptr;
		if (bumper == beaker_bumper01.GetComponent())
			s = &Seq444e14;
		else if (bumper == beaker_bumper02.GetComponent())
			s = &Seq444e34;
		else if (bumper == beaker_bumper03.GetComponent())
			s = &Seq444e54;
		if (s)
			SeqRun(*s, 0);
	}

	void BubblesFirst() { SeqFirst(Seq444ed8); }     // 0x42ce84
	void BubblesRun() { SeqRun(Seq444ed8, 6); }      // 0x42ce94
	void BubblesDown() { SeqBack(Seq444ed8); }       // 0x42cea8

	// ---- the player's parts back (0x42cf50 - ...) ----
	void Diverters(PlayerState& p) // 0x42cf84: the teleporter diverters by the player's setting
	{
		Msg(teleporter_diverter_a, p.Diverter ? 64 : 65, 0.0f);
		Msg(teleporter_diverter_b, p.Diverter ? 65 : 64, 0.0f);
		if (!p.Diverter)
			PodRun(Seq4447cc, g_4447f0);
		else
			PodBack(Seq4447cc, g_4447f0);
	}

	int FlaskLevel();      // 0x431e08
	void FlaskShow();      // 0x431b94
	int BrainPlace();      // 0x4319ac
	void BrainShow();      // 0x431378

	void FlaskLights(PlayerState&) // 0x42cff4
	{
		int lit = FlaskLevel() - 1; // 0 none, 1-4 the flask lights
		Msg(flask_01, 17, lit == 0 ? 1.0f : 0.0f);
		Msg(flask_02, 17, lit == 1 ? 1.0f : 0.0f);
		Msg(flask_03, 17, lit == 2 ? 1.0f : 0.0f);
		Msg(flask_04, 17, lit == 3 ? 1.0f : 0.0f);
		FlaskShow();
	}

	void BodyLights(PlayerState& p) // 0x42d0e0: the monster's parts found (none while being built)
	{
		if (BrainPlace() >= 1)
		{
			for (auto body : {&body01a, &body02a, &body03a, &body04a, &body05a, &body06a})
				Msg(*body, 17, 0.0f);
		}
		else
		{
			Msg(body01a, 17, static_cast<float>(p.Parts[1]));
			Msg(body02a, 17, static_cast<float>(p.Parts[4]));
			Msg(body03a, 17, static_cast<float>(p.Parts[0]));
			Msg(body04a, 17, static_cast<float>(p.Parts[2]));
			Msg(body05a, 17, static_cast<float>(p.Parts[5]));
			Msg(body06a, 17, static_cast<float>(p.Parts[3]));
		}
		BodiesOff();
	}

	void BrainLight(PlayerState& p) // 0x42d244
	{
		Msg(brain, 17, p.s44 > 0 && p.s50 ? 1.0f : 0.0f);
		BrainShow();
	}

	void JackpotBox(PlayerState& p) // 0x42d290: box 1
	{
		char text[128];
		snprintf(text, sizeof text, Text(2041).c_str(), static_cast<long>(p.Jackpot)); // Jackpot\n%ld
		Box(1, text, Forever);
	}

	void AddJackpot(PlayerState& p, int points) // 0x42d2dc: times the multiplier, up to 10,000,000
	{
		p.Jackpot = std::min(p.Jackpot + Multiplier * points, 10000000);
		JackpotBox(p);
	}

	void RestorePlayer(PlayerState& p) // 0x42cf50
	{
		Diverters(p);
		FlaskLights(p);
		BodyLights(p);
		BrainLight(p);
		// 0x42d288: nothing
		JackpotBox(p);
	}

	void NewGameState() // 0x42d310 (the parts' own per-player fields are reset by the table, 0x41a384)
	{
		for (auto& s : Saved)
			ClearPlayer(s);
		ClearPlayer(St);
		RestorePlayer(St);
	}

	void SwitchPlayer(int from, int to) // 0x42d384 (the parts swap theirs with the table, 0x41a3a4)
	{
		Saved[from] = St;
		St = Saved[to];
		RestorePlayer(St);
	}

	// ---- the plunger corks (0x42d534 - 0x42d650) ----
	int g_444f40 = 0;

	void CorkStep(int, void*) // 0x42d534: the light runs up the corks
	{
		component_tag_base *off = nullptr, *on = nullptr;
		bool slow = true;
		switch (g_444f40)
		{
		case 0: on = &cork01; slow = false; break;
		case 1: off = &cork01; on = &cork03; slow = false; break;
		case 2: off = &cork03; on = &cork05; break;
		case 3: off = &cork05; on = &cork04; break;
		case 4: off = &cork04; on = &cork03; break;
		case 5: off = &cork03; on = &cork02; break;
		case 6: off = &cork02; on = &cork01; break;
		default: slow = false; break;
		}
		if (off)
			Msg(*off, 17, 0.0f);
		if (on)
			Msg(*on, 17, 1.0f);
		if (++g_444f40 <= 6)
			timer::set(slow ? 0.1f : 0.03f, nullptr, CorkStep);
	}

	void CorksStart() // 0x42d650
	{
		g_444f40 = 0;
		CorkStep(0, nullptr);
	}

	// ---- the plunger (0x42d668 - 0x42d6f8) ----
	int g_444f44 = 0;                // the "Launch Ball" floater
	int g_444f48 = 0;                // a ball in the shooter lane
	int g_444f4c = 0, g_444f54 = 0;  // the pull sound, the auto release
	int g_444f50 = 0;                // released

	void PullSound(int, void*) // 0x42d668: wave35 every 0.25 s until released
	{
		KillTimer(g_444f4c);
		if (!g_444f50)
		{
			Play(wave35);
			g_444f4c = timer::set(0.25f, nullptr, PullSound);
		}
		else
			g_444f50 = 0;
	}

	void AutoRelease(int, void*) // 0x42d6bc
	{
		Play(wave27);
		KillTimer(g_444f54);
		g_444f50 = 1;
		BubblesDown();
	}

	void TableRules(int code); // 0x432d10

	void Rule_42d6f8(MessageCode code, TPinballComponent*)
	{
		switch (static_cast<int>(code))
		{
		case 1017: // a new ball
			TableRules(1017);
			Multiplier = 1;
			g_44a7f0 = nullptr;
			Msg(cork01, 17, 1.0f);
			Msg(cork02, 17, 0.0f);
			Msg(cork03, 17, 0.0f);
			Msg(cork04, 17, 0.0f);
			Msg(cork05, 17, 0.0f);
			g_444f40 = 0;
			timer::kill(CorkStep); // 0x4295f8
			FloaterRelease(g_444f44);
			g_444f44 = EmitId(plunger.GetComponent(), 3000, Forever); // Launch Ball
			Play(wave39);
			g_444f48 = 1;
			KillTimer(g_444f4c);
			KillTimer(g_444f54);
			break;
		case 1004: // pulled
			if (!g_444f48)
				break;
			Play(wave64);
			KillTimer(g_444f4c);
			g_444f4c = timer::set(0.25f, nullptr, PullSound);
			g_444f50 = 0;
			BubblesRun();
			break;
		case 1005: // released
		case 1009:
			if (g_444f48)
			{
				CorksStart();
				FloaterRelease(g_444f44);
				EmitId(plasma_drop01.GetComponent(), 3002, 5.0f); // Targets Activate Plasma Field
				EmitId(pod02a.GetComponent(), 3502, 5.0f);        // Teleporter
				Play(wave27);
				g_444f50 = 1;
				BubblesDown();
			}
			else if (!g_444f50)
			{
				g_444f50 = 1;
				BubblesDown();
			}
			break;
		case 1019: // relaunched: released by itself after 1.56 s
			Play(wave39);
			KillTimer(g_444f4c);
			g_444f4c = timer::set(0.5f, nullptr, PullSound);
			g_444f50 = 0;
			KillTimer(g_444f54);
			g_444f54 = timer::set(1.56f, nullptr, AutoRelease);
			BubblesRun();
			break;
		default:
			break;
		}
	}

	// ---- the shoot again light (0x42d994 - 0x42daa4): the ball save ----
	int g_444f58 = 0, g_444f5c = 2; // its timer; 0 lit, 1 flashing the last 5 s, 2 off

	void SaveLight(int, void*) // 0x42d994
	{
		if (g_444f5c == 0)
		{
			g_444f5c = 1;
			Msg(shoot_again_light, 17, 0.0f);
			Msg(shoot_again_light, 4, 0.0f);
			g_444f58 = timer::set(5.0f, nullptr, SaveLight);
		}
		else if (g_444f5c == 1)
		{
			g_444f5c = 2;
			Msg(shoot_again_light, 28, 0.0f);
		}
	}

	void SaveOff() // 0x42da10
	{
		Msg(shoot_again_light, 28, 0.0f);
		KillTimer(g_444f58);
		g_444f5c = 2;
	}

	void BallSave(float seconds) // 0x42da48
	{
		SaveOff();
		g_444f5c = 0;
		Msg(shoot_again_light, 17, 1.0f);
		g_444f58 = timer::set(seconds - 5.0f, nullptr, SaveLight);
	}

	bool BallSaveOn() // 0x42daa4
	{
		return g_444f5c != 2;
	}

	// 0x42dab8 - plunger_oneway: the gate swings; the first time each ball, a 15 s ball save
	int g_444f60 = 0;

	void Rule_42dab8(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			Msg(plunger_oneway_animation, 59, 4.0f);
			Msg(plunger_oneway_animation, 60, 0.0f);
			if (g_444f60)
			{
				BallSave(15.0f);
				g_444f60 = 0;
			}
			g_444f48 = 0;
		}
		else if (c == 1017)
		{
			g_444f60 = 1;
			SaveOff();
		}
	}

	// ---- the beaker bumpers and the slingshots (0x42db2c - 0x42dc20) ----
	int g_444f64 = 1000, g_444f68 = 1000, g_444f6c = 10000, g_444f70 = 10, g_444f7c = 400;
	int g_444f74 = 1000, g_444f78 = 0; // the bumpers' value, hits towards the next step

	void BumpersUp() // 0x42db2c
	{
		if (g_444f74 < g_444f6c)
		{
			g_444f74 += g_444f68;
			g_444f78 = 0;
		}
	}

	void BumpersMax() // 0x42db54
	{
		g_444f74 = g_444f6c;
		g_444f78 = 0;
	}

	// 0x42db6c: 1,000 up by 1,000 every 10 hits to 10,000; the bugs run
	void Rule_42db6c(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			ScoreHit(caller, StepValue(g_444f74, g_444f78, g_444f68, g_444f70, g_444f6c));
			if (g_444f78 == 0)
				Play(wave02);
			else
				Play(wave01);
			BugHit(caller);
		}
		else if (c == 1017)
		{
			g_444f74 = g_444f64;
			g_444f78 = 0;
			BugsFirst();
		}
	}

	void Rule_42dc20(MessageCode code, TPinballComponent* caller) // the slingshots: 400
	{
		if (static_cast<int>(code) != 76)
			return;
		ScoreHit(caller, g_444f7c);
		Play(wave01);
	}

	// ---- the monster targets monster_drop01..07 and their knife switches (0x42dc50 - 0x42e0e0) ----
	int g_444f80 = 15000, g_444f84 = 60000, g_444f88 = 15000, g_444f8c = 100000; // the monster targets' values
	int g_444f90 = 0, g_444f94 = 0;
	int g_44a9e8[7] = {};    // each target down
	int g_444f98 = 0, g_444f9c = 0, g_444fa0 = 0;
	component_tag_base* MonsterDrops[7] = {&monster_drop01, &monster_drop02, &monster_drop03, &monster_drop04,
	                                       &monster_drop05, &monster_drop06, &monster_drop07};
	component_tag_base* KnivesA[7] = {&knife_switch01a, &knife_switch02a, &knife_switch03a, &knife_switch04a,
	                                  &knife_switch05a, &knife_switch06a, &knife_switch07a};
	component_tag_base* KnivesB[7] = {&knife_switch01b, &knife_switch02b, &knife_switch03b, &knife_switch04b,
	                                  &knife_switch05b, &knife_switch06b, &knife_switch07b};
	component_tag_base* MonsterLights[7] = {&monster_light01, &monster_light02, &monster_light03, &monster_light04,
	                                        &monster_light05, &monster_light06, &monster_light07};

	void MonstersUp() // 0x42dc50
	{
		g_444f90 = 0;
		for (auto& d : g_44a9e8)
			d = 0;
		g_444f94 = 0;
		for (auto t : MonsterDrops)
			Msg(*t, 56, 0.0f);
		for (int i = 0; i < 7; i++)
		{
			Msg(*KnivesA[i], 17, 0.0f);
			Msg(*KnivesB[i], 17, 1.0f);
		}
		for (auto l : MonsterLights)
			Msg(*l, 17, 0.0f);
	}

	void MonstersDown() // 0x42de98
	{
		for (auto t : MonsterDrops)
			Msg(*t, 55, 0.0f);
		for (int i = 0; i < 7; i++)
		{
			Msg(*KnivesA[i], 17, 1.0f);
			Msg(*KnivesB[i], 17, 0.0f);
		}
		for (auto l : MonsterLights)
			Msg(*l, 17, 0.0f);
	}

	void LifeStart() // 0x42e0bc
	{
		g_444f98 = g_444f80;
		g_444f9c = 0;
		g_444fa0 = 0;
		MonstersUp();
	}

	void LifeEnd() // 0x42e0e0
	{
		MonstersUp();
	}

	void BrainFound(int); // 0x431a4c

	// 0x42e0ec: monster target n down. In Bring Monster to Life (experiment 5) the body comes together (body01-05
	// b lights, the brain's light out at the second); all seven 100,000 and the brain. Else 15,000 and up: all
	// seven ten times that, the teleporter opens.
	void MonsterHit(int n, TPinballComponent* comp)
	{
		g_44a9e8[n - 1] = 1;
		g_444f94++;
		Msg(*KnivesA[n - 1], 17, 1.0f);
		Msg(*KnivesB[n - 1], 17, 0.0f);
		Msg(*MonsterLights[n - 1], 17, 1.0f);
		if (St.Experiment != 5)
		{
			if (g_444f94 == 7)
			{
				ScoreHit(comp, g_444f98 * 10);
				StepValue(g_444f98, g_444f9c, g_444f88, 1, g_444f84);
				timer::set(0.5f, nullptr, [](int, void*) { LifeEnd(); });
				St.Diverter = 0;
				Diverters(St);
				EmitId(pod02a.GetComponent(), 3001, 2.5f); // Teleporter Active
				Play(wave05);
			}
			else
			{
				if (!g_444efc)
					ScoreHit(comp, g_444f98);
				Play(wave04);
			}
			return;
		}
		if (g_444f94 == 7)
		{
			if (BrainPlace() == 0)
				BrainFound(1);
			Play(wave61);
		}
		else
		{
			static component_tag_base* bodiesA[5] = {&body01a, &body02a, &body03a, &body04a, &body05a};
			static component_tag_base* bodiesB[5] = {&body01b, &body02b, &body03b, &body04b, &body05b};
			if (g_444f94 >= 1 && g_444f94 <= 5)
			{
				if (g_444f94 == 2)
				{
					St.s50 = 0;
					BrainLight(St);
				}
				Msg(*bodiesA[g_444f94 - 1], 17, 0.0f);
				Msg(*bodiesB[g_444f94 - 1], 17, 1.0f);
			}
			if (!g_444fa0)
			{
				Play(wave60);
				g_444fa0 = 1;
			}
			else
			{
				Play(wave17);
				g_444fa0 = 0;
			}
		}
		Msg(*MonsterLights[n - 1], 28, 0.0f);
		ScoreHit(comp, g_444f8c);
	}

	template <int N>
	void Rule_Monster(MessageCode code, TPinballComponent* caller) // 0x42e440 (with the new ball), 0x42e46c - 0x42e4f8
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			MonsterHit(N, caller);
		else if (c == 1017 && N == 1)
			LifeStart();
	}

	// ---- the plasma field (0x42e514 - 0x42e880): plasma_a, then b, then d chase until each is shot ----
	int g_445040 = 0, g_445044 = 0, g_445048 = 0;
	int g_44504c = 250000, g_445050 = 250000, g_445054 = 250000, g_445058 = 25000, g_44505c = 150000;
	int g_44aa04[2] = {};
	int g_445060 = 0;

	void PlasmaStart() // 0x42e514
	{
		g_445040 = 1;
		SeqFirst(Seq444fe0);
		SeqRun(Seq444fe0, 4);
	}

	void PlasmaOff() // 0x42e540
	{
		g_445040 = g_445044 = g_445048 = 0;
		SeqOff(Seq444fe0);
		SeqOff(Seq445000);
		SeqOff(Seq445020);
	}

	void PlasmaTargetsUp(); // 0x42e69c

	void PlasmaA() // 0x42e580
	{
		if (!g_445040)
			return;
		g_445040 = 0;
		SeqStopLoop(Seq444fe0);
		Play(wave10);
		ScoreHit(plasma_a_01.GetComponent(), g_44504c);
		g_445044 = 1;
		SeqFirst(Seq445000);
		SeqRun(Seq445000, 4);
	}

	void PlasmaB() // 0x42e5e8
	{
		if (!g_445044)
			return;
		g_445044 = 0;
		SeqStopLoop(Seq445000);
		Play(wave10);
		ScoreHit(plasma_b_01.GetComponent(), g_445050);
		g_445048 = 1;
		SeqFirst(Seq445020);
		SeqRun(Seq445020, 4);
	}

	void PlasmaD() // 0x42e650
	{
		if (!g_445048)
			return;
		g_445048 = 0;
		SeqStopLoop(Seq445020);
		Play(wave10);
		ScoreHit(plasma_d_01.GetComponent(), g_445054);
		PlasmaTargetsUp();
	}

	void PlasmaTargetsUp() // 0x42e69c
	{
		for (auto& d : g_44aa04)
			d = 0;
		g_445060 = 0;
		Msg(plasma_drop01, 56, 0.0f);
		Msg(plasma_drop02, 56, 0.0f);
		Msg(plasma_light01, 17, 0.0f);
		Msg(plasma_light02, 17, 0.0f);
	}

	void PlasmaTargetsDown() // 0x42e708
	{
		Msg(plasma_drop01, 55, 0.0f);
		Msg(plasma_drop02, 55, 0.0f);
		Msg(plasma_light01, 17, 0.0f);
		Msg(plasma_light02, 17, 0.0f);
	}

	// 0x42e764: 25,000; both 150,000 and the plasma field
	void PlasmaHit(int n, TPinballComponent* comp)
	{
		g_44aa04[n - 1] = 1;
		g_445060++;
		Msg(n == 1 ? plasma_light01 : plasma_light02, 17, 1.0f);
		if (g_445060 == 2)
		{
			ScoreHit(comp, g_44505c);
			PlasmaStart();
		}
		else
			ScoreHit(comp, g_445058);
		Play(wave08);
	}

	void Rule_42e854(MessageCode code, TPinballComponent* caller) // plasma_drop01
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			PlasmaHit(1, caller);
		else if (c == 1017)
			PlasmaTargetsUp(); // 0x42e758
	}

	void Rule_42e880(MessageCode code, TPinballComponent* caller) // plasma_drop02
	{
		if (static_cast<int>(code) == 76)
			PlasmaHit(2, caller);
	}

	// ---- Fight Angry Mob: angrymob_drop01..09 (0x42e89c - 0x42ed54) ----
	int g_445064 = 50000, g_445068 = 10000;
	int g_44506c = 0, g_445070 = 0; // the mob beaten so far, the next sound
	void ExperimentEnd(int success); // 0x430a30

	component_tag_base* MobLights[9] = {&monster_light01, &monster_light02, &monster_light03, &monster_light04,
	                                    &monster_light05, &monster_light06, &monster_light07, &plasma_light01,
	                                    &plasma_light02};
	component_tag_base* MobDrops[9] = {&angrymob_drop01, &angrymob_drop02, &angrymob_drop03, &angrymob_drop04,
	                                   &angrymob_drop05, &angrymob_drop06, &angrymob_drop07, &angrymob_drop08,
	                                   &angrymob_drop09};

	void MobStart() // 0x42e89c
	{
		g_44506c = 0;
		g_445070 = 0;
		for (auto d : MobDrops)
			Msg(*d, 56, 0.0f);
		for (auto l : MobLights)
			Msg(*l, 4, 0.0f);
	}

	void MobDown() // 0x42ea00
	{
		for (auto d : MobDrops)
			Msg(*d, 55, 0.0f);
	}

	void MobEnd() // 0x42eab0
	{
		MobDown();
		for (auto l : MobLights)
			Msg(*l, 28, 0.0f);
	}

	// 0x42eb64: 50,000 + 10,000 for each one before; five beaten counts for the player, nine wins
	void MobHit(TPinballComponent* comp)
	{
		static component_tag<TSound>* sounds[5] = {&wave46, &wave47, &wave48, &wave49, &wave50};
		Play(*sounds[g_445070]);
		g_445070 = (g_445070 + 1) % 5;
		for (int i = 0; i < 9; i++)
			if (comp == MobDrops[i]->GetComponent())
			{
				Msg(*MobLights[i], 28, 0.0f);
				break;
			}
		ScoreHit(comp, g_445068 * g_44506c + g_445064);
		g_44506c++;
		if (g_44506c >= 5)
			St.MobDone = 1;
		if (g_44506c == 9)
			ExperimentEnd(1);
	}

	void Rule_42ed2c(MessageCode code, TPinballComponent* caller) // angrymob_drop01
	{
		auto c = static_cast<int>(code);
		if (c == 76)
			MobHit(caller);
		else if (c == 1017)
			MobDown();
	}

	void Rule_42ed54(MessageCode code, TPinballComponent* caller) // angrymob_drop02..09
	{
		if (static_cast<int>(code) == 76)
			MobHit(caller);
	}

	void Rule_42ed6c(MessageCode code, TPinballComponent*) // wallsink_oneway: its gate swings
	{
		if (static_cast<int>(code) != 76)
			return;
		Msg(wallsink_oneway_animation, 59, 4.0f);
		Msg(wallsink_oneway_animation, 60, 0.0f);
	}

	void CopyTag() // 0x42f0d4: the ball's tag goes on with it
	{
		if (auto ball = CollisionBall())
			SetEjectTag(ball->Ft2Tag);
	}

	void Rule_42eda4(MessageCode code, TPinballComponent* caller) // wall_sink2, Hg_exit_sink_01 / 02
	{
		if (static_cast<int>(code) != 76)
			return;
		CopyTag();
		Msg(caller, 67, -1.0f);
	}

	// ---- Igor (0x42edc8): starts the next experiment in single-ball play; during one, 10 s more ----
	int g_444f24 = 0;  // the experiment's seconds
	int g_444f34 = 0;  // the next experiment
	int g_445074 = 0;
	int g_44507c = 150000;
	int g_445078 = 0;  // the "Extend Experiment" floater
	void ExperimentStart(int experiment); // 0x4304c4

	void Rule_42edc8(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		float hold = 2.0f;
		if (c == 76)
		{
			if (St.Experiment)
			{
				g_445074++;
				g_444f24 += 10;
			}
			else if (Table()->MultiballCount <= 1)
			{
				bool extend = true;
				switch (g_444f34)
				{
				case 1: hold = 4.5f; break;
				case 2: hold = 3.5f; break;
				case 3: hold = 5.0f; break;
				case 4: hold = 3.0f; break;
				case 5: hold = 3.75f; extend = false; break;
				default: break;
				}
				ExperimentStart(g_444f34);
				ScoreHit(caller, g_44507c);
				FloaterRelease(g_445078);
				if (extend)
					g_445078 = EmitId(igor_sink.GetComponent(), 3004, Forever); // Extend Experiment
			}
			CopyTag();
			Msg(caller, 67, hold);
		}
		else if (c == 1017)
			g_445074 = 0;
	}

	// ---- the teleporter (0x42eeec - 0x42f0f0) ----
	int g_44508c = 0;      // its timer
	int g_445090 = 1;      // the next clone tag (1-5)
	int g_44aa0c = 0;      // the tag the teleported ball gets
	int g_445094 = 150000;

	void Rule_42eeec(MessageCode code, TPinballComponent*) // teleporter_sink2: out; FT2 72 its sound
	{
		auto c = static_cast<int>(code);
		if (c == 72)
			Play(wave11);
		else if (c == 76)
		{
			CopyTag();
			Msg(teleporter_sink2, 67, -1.0f);
		}
	}

	void TeleportDone(int, void*) // 0x42ef2c
	{
		PodBack(Seq4447ac, g_4447ec);
		KillTimer(g_44508c);
	}

	void TeleportOut(int, void*) // 0x42ef58
	{
		PodRun(Seq4447ac, g_4447ec);
		SetEjectTag(g_44aa0c);
		Msg(teleporter_sink2, 67, 1.0f);
		KillTimer(g_44508c);
		g_44508c = timer::set(2.0f, nullptr, TeleportDone);
	}

	void ClonesReset() // 0x42efb0
	{
		g_445090 = 1;
	}

	// 0x42efc0 - teleporter_sink: 150,000; the ball comes out of teleporter_sink2 with the next clone tag (untagged
	// balls only); the cloning light
	void Rule_42efc0(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			St.Diverter = 1;
			Diverters(St);
			auto ball = CollisionBall();
			if (ball && ball->Ft2Tag == 0)
			{
				g_44aa0c = g_445090;
				if (++g_445090 > 5)
					g_445090 = 1;
			}
			else
				g_44aa0c = 0;
			if (!g_44508c)
				g_44508c = timer::set(1.5f, nullptr, TeleportOut);
			ScoreHit(caller, g_445094);
			Msg(cloning_light, 17, 1.0f);
			EmitId(mercury_ramp.GetComponent(), 3014, 2.5f); // Clone Ball!
			Play(wave16);
			EmitId(pod01a.GetComponent(), 3005, 2.5f); // Ball Teleported
		}
		else if (c == 1017)
			KillTimer(g_44508c);
	}

	int g_4450d0 = 0;

	void TowerSound(int, void*) // 0x42f0f0
	{
		Play(wave12);
		KillTimer(g_4450d0);
	}

	// ---- the tower, the ramps and the lanes (0x42f118 - 0x42fa14) ----
	int g_4450cc = 50000;
	int g_445080 = 2000;   // a brain's IQ point
	int g_445084 = 75000;
	bool BrainTake(int place); // 0x431570: the place's next brain when better (Steal Brain)
	void ElixirPart(int element); // 0x431800: an element into the flask in Make Elixir of Life
	bool FlaskTake(int element); // 0x431ca4
	void GravePartC();     // 0x431280: Raid Graveyard's next part from the element C ramp

	// 0x42f118 - tower_sink: the lightning rod (50,000); Steal Brain's tower brain; in Bring Monster to Life the
	// lightning, and the brain when it is the one; out of igor_sink
	void Rule_42f118(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		float hold = 1.0f;
		if (c == 76)
		{
			switch (St.Experiment)
			{
			case 0:
			case 1:
			case 2:
			case 4:
				ScoreHit(caller, g_4450cc);
				SeqFirst(Seq4450ac);
				SeqRun(Seq4450ac, 5);
				Play(wave14);
				EmitId(tower_sink.GetComponent(), 3012, 2.5f); // Lightning Rod Activated!
				break;
			case 3:
				if (BrainTake(3))
				{
					Play(wave55);
					ScoreHit(caller, g_445080 * St.s44);
				}
				else
					ScoreHit(caller, 400000);
				break;
			case 5:
				SeqFirst(Seq4450ac);
				SeqRun(Seq4450ac, 5);
				Play(wave14);
				if (BrainPlace() == 1)
				{
					BrainFound(2);
					hold = 9.0f;
				}
				break;
			default:
				break;
			}
			CopyTag();
			Msg(igor_sink, 67, hold);
			KillTimer(g_4450d0);
			g_4450d0 = timer::set(1.0f, nullptr, TowerSound);
		}
		else if (c == 1017)
		{
			KillTimer(g_4450d0);
			SeqOff(Seq4450ac);
		}
	}

	void Rule_42f2bc(MessageCode code, TPinballComponent*) // ball_recapture_device
	{
		if (static_cast<int>(code) != 76)
			return;
		CopyTag();
		Msg(ball_recapture_device, 67, 0.25f);
	}

	void FlaskSink(); // 0x4324bc

	void Rule_42f2e4(MessageCode code, TPinballComponent*) // flask_sink
	{
		if (static_cast<int>(code) == 76)
			FlaskSink();
	}

	void Rule_42f2f8(MessageCode code, TPinballComponent*) // teleport_exit_oneway: its gate swings
	{
		if (static_cast<int>(code) != 76)
			return;
		Msg(teleport_exit_oneway_animation, 59, 4.0f);
		Msg(teleport_exit_oneway_animation, 60, 0.0f);
	}

	int g_4450d4 = 25000, g_4450d8 = 25000, g_4450dc = 10000, g_4450e0 = 10000;

	void Rule_42f330(MessageCode code, TPinballComponent* caller) // left_outlane: the recapture device arms
	{
		if (static_cast<int>(code) != 76)
			return;
		ScoreHit(caller, g_4450d4);
		Play(wave20);
		if (PartBusy(recapture_ball_light))
		{
			Msg(ball_recapture_activated_light01, 4, 0.0f);
			Msg(ball_recapture_activated_light02, 4, 0.0f);
		}
	}

	void Rule_42f394(MessageCode code, TPinballComponent* caller) // right_outlane
	{
		if (static_cast<int>(code) != 76)
			return;
		ScoreHit(caller, g_4450d8);
		Play(wave20);
	}

	// 0x42f3c4 / 0x42f478: the returns light their activation light; both lit light the recapture ball light
	void ReturnLane(TPinballComponent* caller, int points, component_tag_base& mine)
	{
		ScoreHit(caller, points);
		if (PartBusy(recapture_activation_light01) && PartBusy(recapture_activation_light02))
		{
			Msg(recapture_activation_light01, 17, 0.0f);
			Msg(recapture_activation_light02, 17, 0.0f);
			Msg(recapture_ball_light, 17, 1.0f);
			Play(wave19);
		}
		else
		{
			Msg(mine, 17, 1.0f);
			Play(wave18);
		}
	}

	void Rule_42f3c4(MessageCode code, TPinballComponent* caller) // left_return
	{
		if (static_cast<int>(code) == 76)
			ReturnLane(caller, g_4450dc, recapture_activation_light02);
	}

	void Rule_42f478(MessageCode code, TPinballComponent* caller) // right_return
	{
		if (static_cast<int>(code) == 76)
			ReturnLane(caller, g_4450e0, recapture_activation_light01);
	}

	// 0x42f52c - mercury_ramp (FT2 86): plasma d; Steal Brain's Farm brain (or 40,000)
	void Rule_42f52c(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 86)
			return;
		PlasmaD();
		if (St.Experiment != 3)
			return;
		if (BrainTake(0))
		{
			Play(wave52);
			ScoreHit(caller, g_445080 * St.s44);
		}
		else
			ScoreHit(caller, 40000);
	}

	// The ramp combos: with the combo light still on, the next value (to the fourth), else the base; 10 s more
	void RampCombo(TPinballComponent* caller, component_tag_base& light, int& step, int base, const int* values)
	{
		if (PartBusy(light))
		{
			ScoreHit(caller, values[std::max(0, std::min(step, 3))]);
			if (step < 3)
				step++;
		}
		else
		{
			ScoreHit(caller, base);
			step = 0;
		}
		Msg(light, 9, 10.0f);
	}

	int g_4450f4 = 50000, g_4450f8[4] = {75000, 150000, 225000, 300000}, g_445108 = 0;
	int g_44510c = 40000, g_445110[4] = {80000, 120000, 160000, 200000}, g_445120 = 0;

	// 0x42f594 - element_b_ramp (FT2 86): plasma a; in Mix Elixir Lecithin for the flask and the combo; Steal
	// Brain's Morgue brain (or 130,000); the graveyard's part
	void Rule_42f594(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 1017)
		{
			g_445108 = 0;
			return;
		}
		if (c != 86)
			return;
		PlasmaA();
		switch (St.Experiment)
		{
		case 0:
			if (FlaskTake(1))
			{
				EmitId(element_b_ramp.GetComponent(), 3007, 2.5f); // Lecithin
				Play(wave69);
			}
			else
				Play(wave22);
			RampCombo(caller, element_b_combo_light, g_445108, g_4450f4, g_4450f8);
			break;
		case 3:
			if (BrainTake(1))
			{
				Play(wave53);
				ScoreHit(caller, g_445080 * St.s44);
			}
			else
				ScoreHit(caller, 130000);
			break;
		case 4:
			ElixirPart(1);
			break;
		case 1:
		case 2:
		case 5:
			Play(wave22);
			ScoreHit(caller, g_4450f4);
			break;
		default:
			break;
		}
	}

	// 0x42f7bc - element_c_ramp (FT2 86): plasma b; Yttrium and the combo; in Fight Angry Mob 75,000; Steal
	// Brain's Joe's Brain (or 210,000); the graveyard's part
	void Rule_42f7bc(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 1017)
		{
			g_445120 = 0;
			return;
		}
		if (c != 86)
			return;
		PlasmaB();
		switch (St.Experiment)
		{
		case 0:
			if (FlaskTake(2))
			{
				EmitId(element_c_ramp.GetComponent(), 3008, 2.5f); // Yttrium
				Play(wave69);
			}
			else
				Play(wave24);
			RampCombo(caller, element_c_combo_light, g_445120, g_44510c, g_445110);
			break;
		case 1:
			if (!St.s40)
			{
				GravePartC();
				Play(wave43);
			}
			ScoreHit(caller, g_445084);
			break;
		case 3:
			if (BrainTake(2))
			{
				Play(wave54);
				ScoreHit(caller, g_445080 * St.s44);
			}
			else
				ScoreHit(caller, 210000);
			break;
		case 4:
			ElixirPart(2);
			break;
		case 2:
		case 5:
			Play(wave24);
			ScoreHit(caller, g_44510c);
			break;
		default:
			break;
		}
	}

	int EmitId0(TPinballComponent* comp, int textId, float seconds) // 0x401828 (style 0)
	{
		return ft2_floaters::EmitTextId(0, comp, textId, 0, 0, seconds);
	}

	// ---- the kickouts (0x42fa14 - 0x42fb50) ----
	int g_445124 = 40000, g_445128 = 75000, g_445088 = 125000;
	void GravePartD(); // 0x4311bc: Raid Graveyard's next part from the element D kickout

	// 0x42fa14 - element_a_kickout: Einsteinium for the flask; the elixir's part; the extra ball when lit
	void Rule_42fa14(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		switch (St.Experiment)
		{
		case 0:
			if (FlaskTake(0))
			{
				EmitId(element_a_kickout.GetComponent(), 3006, 2.5f); // Einsteinium
				Play(wave69);
			}
			else
				Play(wave23);
			ScoreHit(caller, g_445124);
			Msg(element_a_light, 7, 1.25f);
			break;
		case 4:
			ElixirPart(0);
			break;
		case 1:
		case 2:
		case 3:
		case 5:
			Play(wave23);
			ScoreHit(caller, g_445124);
			break;
		default:
			break;
		}
		if (PartBusy(extra_ball_light))
		{
			Table()->ExtraBalls++; // +0x15d
			Msg(extra_ball_light, 17, 0.0f);
			EmitId(extra_ball_light.GetComponent(), 3011, 2.5f); // EXTRA BALL!!!
			Play(wave15);
		}
		Msg(caller, 66, 1.25f);
	}

	// 0x42fb50 - element_d_kickout: Bat Tongue; Raid Graveyard's Head / Left Arm / Left Leg (125,000)
	void Rule_42fb50(MessageCode code, TPinballComponent* caller)
	{
		if (static_cast<int>(code) != 76)
			return;
		switch (St.Experiment)
		{
		case 0:
			if (FlaskTake(3))
			{
				EmitId(element_d_kickout.GetComponent(), 3009, 2.5f); // Bat Tongue
				Play(wave69);
			}
			else
				Play(wave28);
			ScoreHit(caller, g_445128);
			Msg(element_d_light, 7, 1.25f);
			break;
		case 1:
			if (!St.s3c)
			{
				GravePartD();
				Play(wave44);
			}
			ScoreHit(caller, g_445088);
			break;
		case 4:
			ElixirPart(3);
			break;
		case 2:
		case 3:
		case 5:
			Play(wave23);
			ScoreHit(caller, g_445124);
			break;
		default:
			break;
		}
		Msg(caller, 66, 1.25f);
	}

	// ---- the flask kickout (0x42fc74 - 0x42ffec): mix the elements (left flipper) or empty the flask (right) ----
	int g_44512c = 40000, g_445130 = 50000;
	int g_445134 = 0; // asking
	int g_445138 = 0; // the question's floater
	void FlaskEmpty(); // 0x431de0
	bool FlaskFull();  // 0x4317ac

	void FlaskPrompt() // 0x42fc74
	{
		FloaterRelease(g_445138);
		if (g_445134)
			g_445138 = EmitId0(flask_kickout.GetComponent(), 3013, Forever); // Mix Elements (Left Flipper) or ...
	}

	void FlaskChoice(int flipper) // 0x42fcb0: 1 mix, 2 empty
	{
		if (!g_445134 || (flipper != 1 && flipper != 2))
			return;
		if (flipper == 1)
		{
			Msg(flask_kickout, 69, 6.0f); // the ball falls through into the flask (collision group 6)
			Play(wave07);
		}
		else
		{
			int count = 0;
			for (auto f : St.Flask)
				if (f)
					count++;
			FlaskEmpty();
			ScoreHit(flask_kickout.GetComponent(), g_445130 * count);
			Msg(flask_kickout, 66, 1.0f);
			Play(wave03);
		}
		g_445134 = 0;
		FlaskPrompt();
	}

	void FlaskCancel() // 0x42fde8
	{
		if (g_445134)
		{
			Msg(flask_kickout, 66, 1.0f);
			g_445134 = 0;
		}
		FlaskPrompt();
	}

	void FlaskAuto(int, void*) // 0x42fe18: the demo mixes by itself
	{
		if (g_445134)
			FlaskChoice(1);
	}

	// 0x42fe30 - flask_kickout: with something in the flask and no experiment, the question; in Make Elixir of Life
	// with all four the elixir is mixed; else 40,000
	void Rule_42fe30(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		if (c == 1017)
		{
			g_445134 = 0;
			FlaskPrompt();
			timer::kill(FlaskAuto);
			return;
		}
		if (c != 76)
			return;
		switch (St.Experiment)
		{
		case 0:
		case 1:
		case 2:
		case 3:
		case 5:
		{
			bool any = St.Experiment == 0 && (St.Flask[0] || St.Flask[1] || St.Flask[2] || St.Flask[3]);
			if (!any)
			{
				ScoreHit(caller, g_44512c);
				Msg(caller, 66, 1.0f);
				Play(wave06);
				return;
			}
			g_445134 = 1;
			FlaskPrompt();
			if (pb::IsDemo()) // 0x44a4c8
				timer::set(2.0f, nullptr, FlaskAuto);
			break;
		}
		case 4:
			if (FlaskFull())
			{
				Msg(flask_kickout, 69, 6.0f);
				Play(wave07);
			}
			else
			{
				Msg(caller, 66, 1.0f);
				ScoreHit(caller, 40000);
			}
			break;
		default:
			break;
		}
	}

	int g_44513c = 2000, g_445140 = 10000;

	void Rule_42ff88(MessageCode code, TPinballComponent* caller) // spinner01..03: 2,000 and the jackpot +10,000
	{
		auto c = static_cast<int>(code);
		if (c == 75)
		{
			ScoreHit(caller, g_44513c);
			AddJackpot(St, g_445140);
		}
		else if (c == 76)
			Play(wave34);
	}

	void Rule_42ffd0(MessageCode code, TPinballComponent*) // left_flipper
	{
		if (static_cast<int>(code) == 1 && g_445134)
			FlaskChoice(1);
	}

	void Rule_42ffec(MessageCode code, TPinballComponent*) // right_flipper
	{
		if (static_cast<int>(code) == 1 && g_445134)
			FlaskChoice(2);
	}

	// ---- the end of a ball (0x430008 - 0x4304c4) ----
	int g_444f28 = 0, g_444f2c = 0, g_444f30 = 0; // potions, experiments, monster parts this ball
	int g_444f38 = 0;                             // a potion's extra ball given
	int g_444f3c = 0;                             // shoot again
	int g_445144 = 50000, g_445148 = 250000, g_44514c = 100000;
	int Music[7] = {1, 2, 3, 4, 5, 6, 7}; // 0x444f00 - 0x444f18: the table's seven tunes (0x432e30)

	void ExtraBallBox() // 0x430024 (0x430008 clears it): box 9
	{
		if (g_444f3c)
			BoxText(9, 3036, Forever); // EXTRA BALL
		else
			Box(9, "", Forever);
	}

	void ShowBallCount(int left) // the engine's 0x421f24 (pbctrl): balls left, "Ball n" in box 8, game over
	{
		auto t = Table();
		t->ChangeBallCount(left);
		if (left < 1)
			Box(8, "", Forever);
		else
		{
			char text[64];
			snprintf(text, sizeof text, Text(2042).c_str(), static_cast<long>(t->MaxBallCount + 1 - left));
			Box(8, text, Forever);
		}
		if (t->CurrentPlayer + 1 == t->PlayerCount && t->BallCount == 0)
		{
			t->Message(MessageCode::GameOver, 0.0f);
			if (pb::InfoTextBox)
				pb::InfoTextBox->Display(pb::get_rc_string(Msg::STRING135), -1.0);
			pb::chk_highscore();
		}
	}

	void NextBall() // 0x43005c
	{
		auto t = Table();
		ShowBallCount(t->BallCount - 1);
		if (t->CurrentPlayer + 1 == t->PlayerCount && t->BallCount == 0)
			ExperimentStart(6); // the game over tune
		else
		{
			auto from = t->CurrentPlayer;
			t->Message(MessageCode::SwitchToNextPlayer, 0.0f); // FT2 1023
			SwitchPlayer(from, t->CurrentPlayer);
		}
		g_444f3c = 0;
		ExtraBallBox();
	}

	// 0x4300d8: potions x 50,000, experiments x 250,000, monster parts x 100,000 and the held bonus; shown over the
	// drain; the next ball holds this one's
	void Bonus(TPinballComponent*)
	{
		auto t = Table();
		int potions = g_444f28 * g_445144, experiments = g_444f2c * g_445148, parts = g_444f30 * g_44514c;
		int total = potions + experiments + parts, held = St.Held, all = total + held;
		std::string text;
		char line[256];
		auto add = [&](int id, long value)
		{
			snprintf(line, sizeof line, Text(id).c_str(), value);
			text += line;
		};
		add(3037, potions);
		add(3038, experiments);
		add(3039, parts);
		add(3040, held);
		add(3503, all);
		snprintf(line, sizeof line, Text(3504).c_str(), static_cast<long>(t->CurrentPlayer + 1),
		         static_cast<long>(t->CurScore + all));
		text += line;
		Emit(drain.GetComponent(), text, 3.35f);
		ScoreHit(nullptr, all);
		g_444f28 = g_444f2c = g_444f30 = 0;
		St.Held = total;
	}

	void DrainSound() // 0x430270
	{
		if (Rand() % 2 == 0)
			Play(wave65);
		else
			Play(wave67);
	}

	void AllLightsOff(); // 0x432a7c
	int g_445150 = 0;   // the next ball is the rules' own (no feed timer)

	// 0x4302ac - drain: the recapture device brings it back; the ball save; the extra ball; else the bonus and the
	// next ball
	void Rule_4302ac(MessageCode code, TPinballComponent* caller)
	{
		auto c = static_cast<int>(code);
		auto t = Table();
		if (c == 76)
		{
			if (LightFlashing(ball_recapture_activated_light01))
			{
				Msg(ball_recapture_activated_light01, 28, 0.0f);
				Msg(ball_recapture_activated_light02, 28, 0.0f);
				Msg(recapture_ball_light, 17, 0.0f);
				Play(wave33);
				if (t->MultiballCount == 0)
					g_445150 = 1;
				t->MultiballCount++;
				CopyTag();
				Msg(ball_recapture_device, 67, 0.25f);
				return;
			}
			if (t->MultiballCount == 0)
			{
				if (BallSaveOn())
				{
					g_445150 = 1;
					Play(wave70);
					g_444f40 = 0;
					timer::set(1.5f, nullptr, CorkStep);
					Msg(plunger, 1019, 0.0f);
				}
				else if (t->ExtraBalls)
				{
					ExperimentEnd(0);
					DrainSound();
					Bonus(caller);
					t->ExtraBalls--;
					if (t->LightGroup) // +0x10d
						t->LightGroup->Message(Ft2Code(29), 0.0f);
					RestorePlayer(St);
					g_444f3c = 1;
					ExtraBallBox();
				}
				else
				{
					ExperimentEnd(0);
					DrainSound();
					Bonus(caller);
					AllLightsOff();
					NextBall();
				}
			}
			t->Message(MessageCode::ClearTiltLock, 0.0f); // FT2 1012
		}
		else if (c == 72) // the drain's timer: the next ball
		{
			if (!g_445150)
			{
				if (t->BallCount)
					Msg(plunger, 1017, 0.96f);
			}
			else
				g_445150 = 0;
		}
		else if (c == 1017)
		{
			g_445150 = 0;
			g_444f28 = g_444f2c = g_444f30 = 0;
		}
	}

	// ---- the experiments (0x4304c4 start, 0x430a30 end, 0x430d38 the time, 0x430e1c the next) ----
	int g_444f1c = 0, g_444f20 = 0; // the time limit, the countdown
	void GraveTexts();     // 0x4310a8
	void BrainTexts();     // 0x4314f8
	void ElixirTexts();    // 0x4316ec
	void MonsterReset();   // 0x43194c
	void MonsterTexts();   // 0x4318c8
	void ExperimentTime(int, void*); // 0x430d38
	void CountdownTick(int, void*);  // 0x430de0
	void ExperimentChoose(); // 0x430e1c
	int g_4450e4[4] = {};    // Steal Brain: each place's next brain

	void CountdownBox() // 0x430dac: box 3
	{
		char text[32];
		snprintf(text, sizeof text, "%ld", static_cast<long>(g_444f24));
		Box(3, text, Forever);
	}

	void ExperimentStart(int experiment)
	{
		if (experiment < 0 || experiment > 6)
			return;
		St.Experiment = experiment;
		bool timed = false;
		float limit = 0.0f;
		auto modeOff = [] { Msg(igor_light, 28, 0.0f); Msg(element_b_combo_light, 28, 0.0f);
		                    Msg(element_c_combo_light, 28, 0.0f); };
		switch (experiment)
		{
		case 0:
			PlayMusic(Music[0]);
			Msg(igor_light, 4, 0.0f);
			break;
		case 1: // Raid Graveyard for Parts
			PlayMusic(Music[1]);
			Play(wave42);
			modeOff();
			if (!St.s3c)
				Msg(element_d_light, 4, 0.0f);
			if (!St.s40)
				Msg(element_c_combo_light, 4, 0.0f);
			GraveTexts();
			timed = true;
			limit = 40.0f;
			Msg(mode_light04, 27, 0.0f);
			break;
		case 2: // Fight Angry Mob!
			PlayMusic(Music[2]);
			Play(wave45);
			modeOff();
			MonstersDown();
			PlasmaTargetsDown();
			MobStart();
			timed = true;
			limit = 40.0f;
			Msg(mode_light05, 27, 0.0f);
			break;
		case 3: // Steal Brain for Monster
			PlayMusic(Music[3]);
			Play(wave51);
			modeOff();
			Msg(mercury_combo_light, 4, 0.0f);
			Msg(element_b_combo_light, 4, 0.0f);
			Msg(element_c_combo_light, 4, 0.0f);
			Msg(tower_light01, 4, 0.0f);
			Msg(tower_light02, 4, 0.0f);
			for (auto& i : g_4450e4)
				i = 0;
			St.s50 = 1;
			BrainTexts();
			timed = true;
			limit = 40.0f;
			Msg(mode_light03, 27, 0.0f);
			break;
		case 4: // Make Elixir of Life
			PlayMusic(Music[4]);
			Play(wave56);
			modeOff();
			Msg(element_a_light, 4, 0.0f);
			Msg(element_b_combo_light, 4, 0.0f);
			Msg(element_c_combo_light, 4, 0.0f);
			Msg(element_d_light, 4, 0.0f);
			ElixirTexts();
			timed = true;
			limit = 40.0f;
			Msg(mode_light02, 27, 0.0f);
			break;
		case 5: // Bring Monster to Life
			PlayMusic(Music[5]);
			Play(wave59);
			modeOff();
			LifeStart();
			Msg(monster_light01, 4, 0.0f);
			Msg(monster_light02, 4, 0.0f);
			Msg(monster_light03, 4, 0.0f);
			Msg(monster_light04, 4, 0.0f);
			Msg(monster_light05, 4, 0.0f);
			Msg(monster_light06, 4, 0.0f);
			Msg(monster_light07, 4, 0.0f);
			MonsterReset();
			MonsterTexts();
			Msg(mode_light01, 27, 0.0f);
			break;
		case 6: // the game is over
			PlayMusic(Music[6]);
			Msg(igor_light, 28, 0.0f);
			break;
		default:
			break;
		}
		if (!timed)
			return;
		KillTimer(g_444f1c);
		g_444f1c = timer::set(limit, nullptr, ExperimentTime);
		KillTimer(g_444f20);
		g_444f20 = timer::set(1.0f, nullptr, CountdownTick);
		g_444f24 = static_cast<int>(std::floor(limit));
		CountdownBox();
	}

	void GraveFloatersOff();  // 0x43108c
	void BrainFloatersOff();  // 0x431344
	void ElixirFloatersOff(); // 0x4315d4
	void MonsterFloatersOff(); // 0x4318ac

	void ExperimentEnd(int success)
	{
		switch (St.Experiment)
		{
		case 0:
			Msg(igor_light, 28, 0.0f);
			break;
		case 1:
			if (!St.s3c)
				Msg(element_d_light, 16, 0.05f);
			if (!St.s40)
				Msg(element_c_combo_light, 16, 0.05f);
			GraveFloatersOff();
			break;
		case 2:
			if (St.MobDone)
				success = 1;
			LifeStart();
			PlasmaTargetsUp(); // 0x42e758
			MobEnd();
			break;
		case 3:
			Msg(mercury_combo_light, 28, 0.0f);
			Msg(element_b_combo_light, 28, 0.0f);
			Msg(element_c_combo_light, 28, 0.0f);
			Msg(tower_light01, 28, 0.0f);
			Msg(tower_light02, 28, 0.0f);
			if (St.s44 > 0)
				success = 1;
			St.s50 = 1;
			BrainFloatersOff();
			break;
		case 4:
			Msg(element_a_light, 28, 0.0f);
			Msg(element_b_combo_light, 28, 0.0f);
			Msg(element_c_combo_light, 28, 0.0f);
			Msg(element_d_light, 28, 0.0f);
			Msg(flask_kickout_light, 28, 0.0f);
			if (St.s54)
				success = 1;
			ElixirFloatersOff();
			break;
		case 5:
			Msg(monster_light01, 28, 0.0f);
			Msg(monster_light02, 28, 0.0f);
			Msg(monster_light03, 28, 0.0f);
			Msg(monster_light04, 28, 0.0f);
			Msg(monster_light05, 28, 0.0f);
			Msg(monster_light06, 28, 0.0f);
			Msg(monster_light07, 28, 0.0f);
			Msg(tower_light01, 28, 0.0f);
			Msg(tower_light02, 28, 0.0f);
			if (BrainPlace() == 2) // the monster is alive: everything starts over
			{
				success = 1;
				ClearBall(St);
				RestorePlayer(St);
			}
			LifeStart();
			MonsterReset();
			MonsterFloatersOff();
			break;
		default:
			break;
		}
		KillTimer(g_444f1c);
		if (g_444f20)
		{
			KillTimer(g_444f20);
			g_444f24 = 0;
		}
		Box(3, "", Forever);
		if (success)
			g_444f2c++;
		ExperimentStart(0);
		ExperimentChoose();
	}

	void ExperimentTime(int, void*) // 0x430d38: Igor's extensions, 10 s each, else the end
	{
		if (g_445074)
		{
			KillTimer(g_444f1c);
			g_444f1c = timer::set(static_cast<float>(g_445074) * 10.0f, nullptr, ExperimentTime);
			g_445074 = 0;
			return;
		}
		g_444f1c = 0;
		ExperimentEnd(0);
	}

	void CountdownTick(int, void*) // 0x430de0
	{
		g_444f24--;
		CountdownBox();
		KillTimer(g_444f20);
		if (g_444f24 > 0)
			g_444f20 = timer::set(1.0f, nullptr, CountdownTick);
	}

	// 0x430e1c: the next experiment at random from those not done (only Bring Monster to Life once the parts, a
	// brain and the elixir are in hand); its mode light flashes, Igor says which
	void ExperimentChoose()
	{
		Msg(mode_light04, 28, 0.0f);
		Msg(mode_light05, 28, 0.0f);
		Msg(mode_light03, 28, 0.0f);
		Msg(mode_light02, 28, 0.0f);
		Msg(mode_light01, 28, 0.0f);
		int open[5], n = 0;
		if (St.GraveDone)
			Msg(mode_light04, 17, 1.0f);
		else
			open[n++] = 1;
		if (St.MobDone)
			Msg(mode_light05, 17, 1.0f);
		else
			open[n++] = 2;
		if (St.s44 > 0)
			Msg(mode_light03, 17, 1.0f);
		else
			open[n++] = 3;
		if (St.s54)
			Msg(mode_light02, 17, 1.0f);
		else
			open[n++] = 4;
		if (St.GraveDone && St.s44 > 0 && St.s54)
		{
			n = 0;
			open[n++] = 5;
		}
		if (n <= 0)
			return;
		g_444f34 = open[Rand() % n];
		component_tag_base* light = nullptr;
		int textId = 0;
		switch (g_444f34)
		{
		case 1: light = &mode_light04; textId = 3045; break; // Raid Graveyard for Parts
		case 2: light = &mode_light05; textId = 3046; break; // Fight Angry Mob!
		case 3: light = &mode_light03; textId = 3047; break; // Steal Brain for Monster
		case 4: light = &mode_light02; textId = 3048; break; // Make Elixir of Life
		case 5: light = &mode_light01; textId = 3049; break; // Bring Monster to Life
		default: break;
		}
		if (!light)
			return;
		Msg(*light, 15, 0.0f);
		FloaterRelease(g_445078);
		g_445078 = Emit(igor_sink.GetComponent(), Text(textId), Forever);
	}

	// ---- Raid Graveyard (0x43108c - 0x431344) ----
	int g_445154 = 0, g_445158 = 0; // the floaters naming the next parts
	int g_44515c[6] = {3100, 3101, 3102, 3103, 3104, 3105};

	void GraveFloatersOff()
	{
		FloaterRelease(g_445154);
		FloaterRelease(g_445158);
	}

	void GraveTexts()
	{
		if (St.Experiment != 1)
			return;
		FloaterRelease(g_445154);
		if (!St.s3c && St.s34 >= 0 && St.s34 <= 2)
			g_445154 = EmitId(element_d_kickout.GetComponent(), g_44515c[St.s34], Forever);
		FloaterRelease(g_445158);
		if (!St.s40 && St.s38 >= 3 && St.s38 <= 5)
			g_445158 = EmitId(element_c_ramp.GetComponent(), g_44515c[St.s38], Forever);
	}

	// 0x4311bc / 0x431280: the next part (D: 0-2, C: 3-5) found; both sets: the experiment is done
	void GravePart(int& next, int last, int& setDone, component_tag_base& light)
	{
		if (next < 0 || next > 5 || St.Parts[next])
			return;
		St.Parts[next] = 1;
		g_444f30++;
		BodyLights(St);
		if (++next > last)
		{
			setDone = 1;
			Msg(light, 16, 0.05f);
		}
		GraveTexts();
		if (St.s3c && St.s40)
		{
			St.GraveDone = 1;
			ExperimentEnd(1);
		}
	}

	void GravePartD() { GravePart(St.s34, 2, St.s3c, element_d_light); }
	void GravePartC() { GravePart(St.s38, 5, St.s40, element_c_combo_light); }

	// ---- Steal Brain (0x431344 - 0x4315d4) ----
	int g_445174 = 0, g_445178 = 0, g_44517c = 0, g_445180 = 0;
	int g_445184[4][4] = {{3200, 3201, 3202, 3203}, {3204, 3205, 3206, 3207}, {3208, 3209, 3210, 3211},
	                      {3212, 3213, 3214, 3215}}; // the brains' names
	int g_4451c4[4][4] = {{5, 10, 15, 20}, {35, 45, 55, 65}, {75, 85, 95, 105}, {140, 160, 180, 200}}; // their IQ

	void BrainFloatersOff()
	{
		FloaterRelease(g_445174);
		FloaterRelease(g_445178);
		FloaterRelease(g_44517c);
		FloaterRelease(g_445180);
	}

	void BrainShow() // 0x431378: box 4, the brain held
	{
		if (St.s44 && St.s48 >= 0 && St.s48 < 4 && St.s4c >= 0 && St.s4c < 4)
			BoxText(4, g_445184[St.s48][St.s4c], Forever);
		else
			Box(4, "", Forever);
	}

	// 0x431404: a place with a better brain left names it; else its light goes out
	void BrainPlaceText(int& floater, int place, component_tag_base& tag)
	{
		FloaterRelease(floater);
		if (g_4450e4[place] <= 3 && place >= St.s48)
		{
			floater = EmitId(tag.GetComponent(), 3216 + place, Forever);
			return;
		}
		switch (place)
		{
		case 0: Msg(mercury_combo_light, 28, 0.0f); break;
		case 1: Msg(element_b_combo_light, 28, 0.0f); break;
		case 2: Msg(element_c_combo_light, 28, 0.0f); break;
		case 3:
			Msg(tower_light01, 28, 0.0f);
			Msg(tower_light02, 28, 0.0f);
			break;
		default: break;
		}
	}

	void BrainTexts()
	{
		if (St.Experiment != 3)
			return;
		BrainPlaceText(g_445174, 0, mercury_ramp);
		BrainPlaceText(g_445178, 1, element_b_ramp);
		BrainPlaceText(g_44517c, 2, element_c_ramp);
		BrainPlaceText(g_445180, 3, tower_sink);
	}

	bool BrainTake(int place)
	{
		auto next = g_4450e4[place];
		if (next > 3)
			return false;
		auto iq = g_4451c4[place][next];
		if (iq <= St.s44)
			return false;
		St.s44 = iq;
		St.s48 = place;
		St.s4c = next;
		g_4450e4[place]++;
		BrainTexts();
		BrainLight(St);
		return true;
	}

	// ---- Make Elixir of Life (0x4315d4 - 0x4318ac) ----
	int g_445204 = 0, g_445208 = 0, g_44520c = 0, g_445210 = 0, g_445214 = 0;
	int g_445218[4] = {3300, 3301, 3302, 3303};
	int g_44522c[4] = {100000, 150000, 200000, 250000};

	void ElixirFloatersOff()
	{
		FloaterRelease(g_445204);
		FloaterRelease(g_445208);
		FloaterRelease(g_44520c);
		FloaterRelease(g_445210);
		FloaterRelease(g_445214);
	}

	// 0x431610: an element not yet in the flask names it at its shot; else the shot's light goes out
	void ElixirPlaceText(int& floater, int element, component_tag_base& tag)
	{
		FloaterRelease(floater);
		if (!St.Flask[element])
		{
			floater = EmitId(tag.GetComponent(), g_445218[element], Forever);
			return;
		}
		switch (element)
		{
		case 0: Msg(element_a_light, 28, 0.0f); break;
		case 1: Msg(element_b_combo_light, 28, 0.0f); break;
		case 2: Msg(element_c_combo_light, 28, 0.0f); break;
		case 3: Msg(element_d_light, 28, 0.0f); break;
		default: break;
		}
	}

	void ElixirTexts()
	{
		if (St.Experiment != 4)
			return;
		ElixirPlaceText(g_445204, 0, element_a_kickout);
		ElixirPlaceText(g_445208, 1, element_b_ramp);
		ElixirPlaceText(g_44520c, 2, element_c_ramp);
		ElixirPlaceText(g_445210, 3, element_d_kickout);
		FloaterRelease(g_445214);
		if (FlaskFull())
		{
			g_445214 = EmitId(flask_kickout.GetComponent(), 3304, Forever); // Mix Elixir of Life
			Msg(flask_kickout_light, 4, 0.0f);
		}
	}

	bool FlaskFull()
	{
		return St.Flask[0] && St.Flask[1] && St.Flask[2] && St.Flask[3];
	}

	void ElixirPart(int element)
	{
		if (St.Flask[element])
			return;
		auto level = FlaskLevel();
		if (level < 0 || level > 3)
			return;
		ScoreHit(flask_sink.GetComponent(), g_44522c[level]);
		FlaskTake(element);
		Play(level == 3 ? wave66 : wave57);
		ElixirTexts();
	}

	// ---- Bring Monster to Life (0x4318ac - 0x431b94) ----
	int g_44523c = 0; // 0 assembling, 1 the brain placed (the tower lit), 2 alive
	int g_445240 = 0, g_445244 = 0, g_445248 = 0, g_44524c = 0, g_445250 = 0;

	void MonsterFloatersOff()
	{
		FloaterRelease(g_44524c);
		FloaterRelease(g_445250);
	}

	void MonsterTexts()
	{
		if (St.Experiment != 5)
			return;
		MonsterFloatersOff();
		if (g_44523c == 0)
			g_44524c = EmitId(monster_drop04.GetComponent(), 3400, Forever); // Assemble Monster
		else if (g_44523c == 1)
			g_445250 = EmitId(tower_sink.GetComponent(), 3401, Forever); // Bring Monster to Life
	}

	void MonsterReset()
	{
		g_44523c = 0;
		KillTimer(g_445240);
		KillTimer(g_445244);
		KillTimer(g_445248);
		ChainsFirst();
		St.s50 = 1;
	}

	int BrainPlace() // 0x4319ac: the monster's stage
	{
		return g_44523c;
	}

	void MonsterDone(int, void*) // 0x4319b8
	{
		g_445240 = 0;
		ExperimentEnd(1);
	}

	void BodiesRun(int, void*) // 0x4319c8
	{
		g_445244 = 0;
		Play(wave62);
		SeqRun(Seq444c74, 0);
		SeqRun(Seq444c94, 0);
		SeqRun(Seq444cb4, 0);
		SeqRun(Seq444cd4, 0);
		SeqRun(Seq444cf4, 0);
		SeqRun(Seq444d14, 0);
	}

	void MonsterLaugh(int, void*) // 0x431a38
	{
		g_445248 = 0;
		Play(wave68);
	}

	void BrainFound(int stage) // 0x431a4c: 1 the monster assembled, 2 alive: the jackpot
	{
		if (stage - 1 != g_44523c)
			return;
		g_44523c = stage;
		if (stage == 1)
		{
			SeqFirst(Seq444c74);
			SeqFirst(Seq444c94);
			SeqFirst(Seq444cb4);
			SeqFirst(Seq444cd4);
			SeqFirst(Seq444cf4);
			SeqFirst(Seq444d14);
			Msg(tower_light01, 4, 0.0f);
			Msg(tower_light02, 4, 0.0f);
		}
		else if (stage == 2)
		{
			ScoreHit(tower_sink.GetComponent(), St.Jackpot);
			St.Jackpot = 1000000;
			JackpotBox(St);
			ChainsRun();
			Msg(tower_light01, 28, 0.0f);
			Msg(tower_light02, 28, 0.0f);
			g_445240 = timer::set(20.0f, nullptr, MonsterDone);
			g_445244 = timer::set(2.0f, nullptr, BodiesRun);
			g_445248 = timer::set(6.0f, nullptr, MonsterLaugh);
		}
		MonsterTexts();
	}

	// ---- the flask (0x431b94 - 0x432624) ----
	void FlaskShow() // 0x431b94: box 5
	{
		std::string text = Text(3015); // Flask Contains:
		int n = 0;
		for (int i = 0; i < 4; i++)
			if (St.Flask[i])
			{
				text += Text(3016 + i);
				n++;
			}
		if (!n)
			text += Text(3020); // Empty
		Box(5, text, Forever);
	}

	bool FlaskTake(int element) // 0x431ca4: an element into the flask, when not in it
	{
		if (element < 0 || element > 3 || St.Flask[element])
			return false;
		St.Flask[element] = 1;
		FlaskLights(St);
		return true;
	}

	void FlaskEmpty()
	{
		for (auto& f : St.Flask)
			f = 0;
		FlaskLights(St);
	}

	int FlaskLevel() // 0x431e08: the elements in the flask
	{
		int n = 0;
		for (auto f : St.Flask)
			if (f)
				n++;
		return n;
	}

	int FlaskBits() // 0x431e28
	{
		return (St.Flask[0] ? 1 : 0) | (St.Flask[1] ? 2 : 0) | (St.Flask[2] ? 4 : 0) | (St.Flask[3] ? 8 : 0);
	}

	int g_4452b4 = 0, g_4452b8 = 0; // the points potion's step, the multiplier potion's step
	int g_4452bc[6] = {10000, 25000, 50000, 100000, 250000, 500000};
	int g_4452d4[4] = {2, 3, 4, 5};
	int g_4452e4[16] = {-1, 1, 2, 5, 3, 6, 9, 11, 4, 7, 8, 12, 10, 13, 14, 15}; // the elements -> the potion

	void MultiplierLights()
	{
		Msg(table_multiplier_light01, 17, Multiplier == 2 ? 1.0f : 0.0f);
		Msg(table_multiplier_light02, 17, Multiplier == 3 ? 1.0f : 0.0f);
		Msg(table_multiplier_light03, 17, Multiplier == 4 ? 1.0f : 0.0f);
		Msg(table_multiplier_light04, 17, Multiplier == 5 ? 1.0f : 0.0f);
	}

	void Potion(int potion) // 0x431e60
	{
		auto sink = flask_sink.GetComponent();
		int textId = -1;
		switch (potion)
		{
		case 1: // Points Awarded!
			if (g_4452b4 < 0 || g_4452b4 > 5)
				break;
			ScoreHit(sink, g_4452bc[g_4452b4]);
			if (g_4452b4 < 5)
				g_4452b4++;
			Play(wave36);
			textId = 3021;
			break;
		case 2: // Jackpot Increased!
			AddJackpot(St, 500000);
			Play(wave40);
			textId = 3022;
			break;
		case 3: // Teleporter Active!
			St.Diverter = 0;
			Diverters(St);
			EmitId(pod02a.GetComponent(), 3001, 2.5f); // Teleporter Active
			textId = 3023;
			break;
		case 4: // Bumpers Increased!
			BumpersUp();
			Play(wave38);
			textId = 3024;
			break;
		case 5: // Shoot Again Light On!
			BallSave(30.0f);
			Play(wave36);
			textId = 3025;
			break;
		case 6: // Cloning Light On!
			Msg(cloning_light, 17, 1.0f);
			EmitId(mercury_ramp.GetComponent(), 3014, 2.5f); // Clone Ball!
			Play(wave41);
			textId = 3026;
			break;
		case 7: // Max Bumpers!
			BumpersMax();
			Play(wave38);
			textId = 3027;
			break;
		case 8: // Plasma Field Activated!
			PlasmaStart();
			textId = 3028;
			break;
		case 9: // Table Multiplier Increased!
			if (g_4452b8 < 0 || g_4452b8 > 3)
				break;
			Multiplier = g_4452d4[g_4452b8];
			MultiplierLights();
			if (g_4452b8 < 3)
				g_4452b8++;
			Play(wave37);
			textId = 3029;
			break;
		case 10: // 500K POINTS!!!
			ScoreHit(sink, 500000);
			Play(wave36);
			textId = 3030;
			break;
		case 11: // Extra Ball Light On! (once a ball; else 500K and the jackpot +500K)
			if (!g_444f38 && !g_444f3c)
			{
				Msg(extra_ball_light, 17, 1.0f);
				EmitId(element_a_kickout.GetComponent(), 3010, 2.5f); // Extra Ball Available!
				ScoreHit(sink, 1000000);
				Play(wave36);
				textId = 3031;
				g_444f38 = 1;
			}
			else
			{
				ScoreHit(sink, 500000);
				AddJackpot(St, 500000);
				Play(wave36);
				textId = 3500;
			}
			break;
		case 12: // 1 MILLION POINTS!!!
			ScoreHit(sink, 1000000);
			Play(wave36);
			textId = 3032;
			break;
		case 13: // MULTI-BALL!!!: a ball from Igor, the wall sink and the teleporter
			CopyTag();
			Msg(igor_sink, 67, 1.0f);
			CopyTag();
			Msg(wall_sink2, 67, 1.0f);
			CopyTag();
			Msg(teleporter_sink2, 67, 1.0f);
			Table()->MultiballCount += 3;
			Play(wave13);
			textId = 3033;
			break;
		case 14: // Table Multiplier 5X!!!
			g_4452b8 = 3;
			Multiplier = 5;
			MultiplierLights();
			Play(wave37);
			textId = 3034;
			break;
		case 15: // EXTRA BALL!!! (once a ball; else a million and the jackpot +1,000,000)
			if (!g_444f38 && !g_444f3c)
			{
				Table()->ExtraBalls++;
				ScoreHit(sink, 1000000);
				Play(wave15);
				textId = 3035;
				g_444f38 = 1;
			}
			else
			{
				ScoreHit(sink, 1000000);
				AddJackpot(St, 1000000);
				Play(wave15);
				textId = 3501;
			}
			break;
		default:
			break;
		}
		if (textId != -1)
			EmitId(sink, textId, 2.5f);
	}

	void PotionsReset() // 0x432438
	{
		Msg(cloning_light, 17, 0.0f);
		Multiplier = 1;
		Msg(table_multiplier_light01, 17, 0.0f);
		Msg(table_multiplier_light02, 17, 0.0f);
		Msg(table_multiplier_light03, 17, 0.0f);
		Msg(table_multiplier_light04, 17, 0.0f);
		SeqOff(Seq445294);
		g_444f38 = 0;
	}

	// 0x4324bc - the ball in the flask: the potion of its elements (in Make Elixir of Life with all four, the
	// elixir: 500,000); the next ball from the plunger
	void FlaskSink()
	{
		if (St.Experiment != 4)
		{
			auto bits = FlaskBits();
			auto potion = g_4452e4[bits & 15];
			if (potion != -1)
				Potion(potion);
			g_444f28++;
			FlaskEmpty();
			SeqFirst(Seq445294);
			SeqRun(Seq445294, 5);
			Play(wave29);
		}
		else
		{
			St.s54 = 1;
			FlaskEmpty();
			SeqFirst(Seq445294);
			SeqRun(Seq445294, 5);
			ElixirTexts();
			Play(wave58);
			ScoreHit(flask_sink.GetComponent(), 500000);
			ExperimentEnd(1);
		}
		Table()->MultiballCount--;
		g_444f40 = 0;
		timer::set(1.5f, nullptr, CorkStep);
		Msg(plunger, 1019, 0.0f);
	}

	// ---- the mercury (0x432624 - 0x432990): the input sink; with the cloning light two clones from the tubes ----
	int g_445324 = 0, g_445328 = 0, g_445344 = 0, g_445340 = 0;
	int g_44532c = 25000, g_445330[4] = {50000, 100000, 150000, 200000};

	void PoolSound1(int, void*) // 0x432624
	{
		PoolRun();
		Play(wave32);
		KillTimer(g_445324);
	}

	void PoolSound2(int, void*) // 0x432650
	{
		PoolRun();
		Play(wave32);
		KillTimer(g_445328);
	}

	bool CloneBalls(int tag) // 0x43267c: up to four balls
	{
		auto t = Table();
		if (t->MultiballCount > 3)
			return false;
		SetEjectTag(tag);
		Msg(Hg_exit_sink_01, 67, 0.5f);
		SetEjectTag(tag);
		Msg(Hg_exit_sink_02, 67, 1.5f);
		KillTimer(g_445324);
		g_445324 = timer::set(0.5f, nullptr, PoolSound1);
		KillTimer(g_445328);
		g_445328 = timer::set(1.5f, nullptr, PoolSound2);
		t->MultiballCount += 2;
		return true;
	}

	void MercuryServe(int, void*) // 0x432740: the ball comes back from the plunger
	{
		g_444f40 = 0;
		timer::set(1.5f, nullptr, CorkStep);
		Msg(plunger, 1019, 0.0f);
	}

	void MercuryBall(int tag) // 0x432774
	{
		if (PartBusy(cloning_light) && CloneBalls(tag))
		{
			Play(wave30);
			return;
		}
		timer::set(1.5f, nullptr, MercuryServe);
		if (PartBusy(mercury_combo_light))
		{
			ScoreHit(mercury_ramp.GetComponent(), g_445330[std::max(0, std::min(g_445340, 3))]);
			if (g_445340 < 3)
				g_445340++;
			Play(wave31);
		}
		else
		{
			ScoreHit(mercury_ramp.GetComponent(), g_44532c);
			g_445340 = 0;
			Play(wave30);
		}
		Msg(mercury_combo_light, 9, 10.0f);
	}

	void MercuryReset() // 0x4328b0
	{
		g_445340 = 0;
		PoolFirst();
		timer::kill(MercuryServe);
	}

	void MercuryLater(int, void* arg) // 0x4328cc
	{
		g_445344 = 0;
		MercuryBall(static_cast<int>(reinterpret_cast<intptr_t>(arg)));
	}

	// 0x4328dc - mercury_input_sink: the ball is taken; half a second later the clones or the ball back
	void Rule_4328dc(MessageCode code, TPinballComponent*)
	{
		auto c = static_cast<int>(code);
		if (c == 76)
		{
			PoolRun();
			KillTimer(g_445344);
			auto ball = CollisionBall();
			int tag = ball ? ball->Ft2Tag : 0; // +0x140
			g_445344 = timer::set(0.5f, reinterpret_cast<void*>(static_cast<intptr_t>(tag)), MercuryLater);
			Table()->MultiballCount--;
		}
		else if (c == 1017)
		{
			KillTimer(g_445344);
			KillTimer(g_445324);
			KillTimer(g_445328);
		}
	}

	// ---- the notices (0x432990 - 0x432a7c): box 6 ----
	int g_445348 = 0, g_445358 = 0;
	int g_44534c[3] = {3041, 3042, 3043};

	void NoticeOff(int, void*) // 0x432990
	{
		Box(6, "", Forever);
		KillTimer(g_445358);
	}

	void Notice(int event) // 0x4329d4: 0x5f a nudge, 0x60 the tilt
	{
		if (event == 0x5f)
		{
			PoolDrain();
			auto id = g_44534c[g_445348];
			g_445348 = (g_445348 + 1) % 3;
			BoxText(6, id, Forever);
			KillTimer(g_445358);
			g_445358 = timer::set(2.5f, nullptr, NoticeOff);
		}
		if (event == 0x60)
		{
			PoolDrain();
			BoxText(6, 3044, Forever); // TILT!!!
			KillTimer(g_445358);
		}
	}

	void AllLightsOff() // 0x432a7c: every override off
	{
		component_tag_base* lights[] = {
			&monster_light01, &monster_light02, &monster_light03, &monster_light04, &monster_light05,
			&monster_light06, &monster_light07, &plasma_light01, &plasma_light02, &extra_ball_light,
			&recapture_activation_light01, &recapture_activation_light02, &recapture_ball_light, &igor_light,
			&element_a_light, &element_d_light, &cloning_light, &element_b_combo_light, &element_c_combo_light,
			&mercury_combo_light, &shoot_again_light, &tower_light01, &tower_light02, &flask_kickout_light,
			&table_multiplier_light01, &table_multiplier_light02, &table_multiplier_light03,
			&table_multiplier_light04, &mode_light04, &mode_light05, &mode_light03, &mode_light02, &mode_light01,
			&ball_recapture_activated_light01, &ball_recapture_activated_light02};
		for (auto light : lights)
			Msg(*light, 28, 0.0f);
	}

	// ---- the rule table (0x444004) ----
	using RuleFn = void (*)(MessageCode, TPinballComponent*);

	struct RuleEntry
	{
		component_tag_base* Tag;
		RuleFn Fn;
	};

	RuleEntry Rules[] = {
		{&plunger, Rule_42d6f8}, {&plunger_oneway, Rule_42dab8}, {&beaker_bumper01, Rule_42db6c},
		{&beaker_bumper02, Rule_42db6c}, {&beaker_bumper03, Rule_42db6c}, {&slingshot_left, Rule_42dc20},
		{&slingshot_right, Rule_42dc20}, {&monster_drop01, Rule_Monster<1>}, {&monster_drop02, Rule_Monster<2>},
		{&monster_drop03, Rule_Monster<3>}, {&monster_drop04, Rule_Monster<4>}, {&monster_drop05, Rule_Monster<5>},
		{&monster_drop06, Rule_Monster<6>}, {&monster_drop07, Rule_Monster<7>}, {&plasma_drop01, Rule_42e854},
		{&plasma_drop02, Rule_42e880}, {&angrymob_drop01, Rule_42ed2c}, {&angrymob_drop02, Rule_42ed54},
		{&angrymob_drop03, Rule_42ed54}, {&angrymob_drop04, Rule_42ed54}, {&angrymob_drop05, Rule_42ed54},
		{&angrymob_drop06, Rule_42ed54}, {&angrymob_drop07, Rule_42ed54}, {&angrymob_drop08, Rule_42ed54},
		{&angrymob_drop09, Rule_42ed54}, {&mercury_input_sink, Rule_4328dc}, {&igor_sink, Rule_42edc8},
		{&teleporter_sink2, Rule_42eeec}, {&wall_sink2, Rule_42eda4}, {&wallsink_oneway, Rule_42ed6c},
		{&teleporter_sink, Rule_42efc0}, {&tower_sink, Rule_42f118}, {&ball_recapture_device, Rule_42f2bc},
		{&flask_sink, Rule_42f2e4}, {&Hg_exit_sink_01, Rule_42eda4}, {&Hg_exit_sink_02, Rule_42eda4},
		{&teleport_exit_oneway, Rule_42f2f8}, {&left_outlane, Rule_42f330}, {&left_return, Rule_42f3c4},
		{&right_outlane, Rule_42f394}, {&right_return, Rule_42f478}, {&mercury_ramp, Rule_42f52c},
		{&element_b_ramp, Rule_42f594}, {&element_c_ramp, Rule_42f7bc}, {&element_a_kickout, Rule_42fa14},
		{&element_d_kickout, Rule_42fb50}, {&flask_kickout, Rule_42fe30}, {&spinner01, Rule_42ff88},
		{&spinner02, Rule_42ff88}, {&spinner03, Rule_42ff88}, {&left_flipper, Rule_42ffd0},
		{&right_flipper, Rule_42ffec}, {&drain, Rule_4302ac},
	};
	static_assert(sizeof Rules / sizeof Rules[0] == 53, "the original table has 53 entries");

	std::unordered_map<TPinballComponent*, RuleFn> RuleOf;

	// ---- the skill shot (0x432eec, 0x4330ac): the first part hit after the launch ----
	int g_444ef8 = 0;

	void SkillShot(TPinballComponent* comp) // 0x432eec
	{
		if (comp == plunger_oneway.GetComponent() || comp == plunger.GetComponent())
			return;
		Msg(monster_light01, 28, 0.0f);
		Msg(monster_light02, 28, 0.0f);
		Msg(monster_light03, 28, 0.0f);
		Msg(monster_light04, 28, 0.0f);
		Msg(monster_light05, 28, 0.0f);
		Msg(monster_light06, 28, 0.0f);
		Msg(monster_light07, 28, 0.0f);
		if (comp == monster_drop01.GetComponent())
		{
			ScoreHit(comp, 1000000);
			PlasmaStart();
		}
		else if (comp == monster_drop02.GetComponent())
		{
			if (St.Experiment == 0)
			{
				ExperimentStart(g_444f34);
				ScoreHit(comp, g_44507c);
				FloaterRelease(g_445078);
				g_445078 = EmitId(igor_sink.GetComponent(), 3004, Forever); // Extend Experiment
			}
		}
		else if (comp == monster_drop03.GetComponent())
			ScoreHit(comp, 500000);
		else if (comp == monster_drop04.GetComponent())
			ScoreHit(comp, 100000);
		else if (comp == monster_drop05.GetComponent() || comp == monster_drop06.GetComponent() ||
		         comp == monster_drop07.GetComponent())
			ScoreHit(comp, 50000);
		else
			ScoreHit(comp, 10000);
		g_444ef8 = 0;
		g_444efc = 1; // the part's own points are not given for this hit
	}

	void SkillRule(int code, TPinballComponent* comp) // 0x4330ac: every message to the rules
	{
		if (code == 1017)
		{
			g_444ef8 = 1;
			Msg(monster_light01, 4, 0.0f);
			Msg(monster_light02, 4, 0.0f);
			Msg(monster_light03, 4, 0.0f);
			Msg(monster_light04, 4, 0.0f);
			Msg(monster_light05, 4, 0.0f);
			Msg(monster_light06, 4, 0.0f);
			Msg(monster_light07, 4, 0.0f);
		}
		else if (code == 76)
		{
			if (g_444efc)
				g_444efc = 0;
			if (g_444ef8)
				SkillShot(comp);
		}
	}

	// 0x42d4ec: a part's message to its rule, the skill shot first
	void RuleCall(int code, TPinballComponent* comp)
	{
		SkillRule(code, comp);
		if (!comp)
			return;
		auto rule = RuleOf.find(comp);
		if (rule != RuleOf.end())
			rule->second(static_cast<MessageCode>(code), comp);
	}

	// 0x432d10: the table's messages
	void TableRules(int code)
	{
		switch (code)
		{
		case 1011: // tilt
			SaveOff(); // 0x42da98
			FlaskCancel();
			AllLightsOff();
			break;
		case 1014: // a new game
			NewGameState();
			ExperimentStart(0);
			Play(wave63);
			break;
		case 1015: // the table loaded: its tunes (0x403ba8 tabf1..7, here Music)
			break;
		case 1017: // a new ball: every rule hears it (the plunger's own told it)
			for (auto& entry : Rules)
				if (entry.Tag != &plunger)
					entry.Fn(static_cast<MessageCode>(1017), entry.Tag->GetComponent());
			BubblesFirst();
			PlasmaOff();
			PotionsReset();
			MercuryReset();
			PodsFirst();
			BodiesOff();
			ChainsFirst();
			BugsFirst();
			NoticeOff(0, nullptr);
			Box(6, "", Forever);
			g_445348 = 0;
			ExperimentEnd(0);
			break;
		case 1026: // the table's reset
			ClonesReset();
			g_444f48 = 0;
			g_4452b4 = 0;
			g_4452b8 = 0;
			ExperimentEnd(0);
			g_444f3c = 0;
			ExtraBallBox();
			NoticeOff(0, nullptr);
			g_445348 = 0;
			break;
		default:
			break;
		}
	}

	// 0x43317c: the cheat keys - '0'-'5' an experiment (none running), '9' the next one; K the cloning light,
	// M / N the bubbles
	void MadCheatKey(int key)
	{
		if (key >= '0' && key <= '9' && St.Experiment == 0)
		{
			auto n = key - '0';
			if (n <= 5)
				ExperimentStart(n);
			else if (n == 9)
				ExperimentStart(g_444f34);
		}
		if (key == 'K')
			Msg(cloning_light, 17, 1.0f);
		if (key == 'M')
			BubblesDown();
		if (key == 'N')
			BubblesRun();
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

bool ft2_mad_rules::Wanted()
{
	return !getenv("FT2_MAD_OLD"); // FT2_MAD_OLD=1: the earlier re-created rules (ft2_control.cpp) instead
}

bool ft2_mad_rules::WantedHere()
{
	if (!Wanted())
		return false;
	std::string t = pb::TableFile;
	auto slash = t.find_last_of("/\\");
	if (slash != std::string::npos)
		t = t.substr(slash + 1);
	for (auto& ch : t)
		ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
	return t == "MAD.DAT";
}

bool ft2_mad_rules::Link(TPinballTable* table)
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
		ftlog::Line("Mad Scientist rules: " + std::to_string(missing) + " parts not on the table:" + names);
	for (auto& entry : Rules)
		if (auto comp = entry.Tag->GetComponent())
			RuleOf[comp] = entry.Fn;
	TagFields.clear();
	TRamp::Ft1Events = true;
	TFT2Animation::Ft2Arrived = AnimationArrived;
	Active = true;
	return true;
}

void ft2_mad_rules::Clear()
{
	if (!Active)
		return;
	Active = false;
	RuleOf.clear();
	TRamp::Ft1Events = false;
	TFT2Animation::Ft2Arrived = nullptr;
}

bool ft2_mad_rules::Handle(MessageCode code, TPinballComponent* cmp)
{
	if (!Active)
		return false;
	RuleCall(ToFt2(code, cmp), cmp);
	return true;
}

bool ft2_mad_rules::TableHandler(MessageCode code)
{
	if (!Active)
		return false;
	switch (code)
	{
	case MessageCode::Reset:
		Multiplier = 1;
		TableRules(1026);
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

void ft2_mad_rules::Event(int event)
{
	if (Active && !pb::IsDemo())
		Notice(event);
}

void ft2_mad_rules::CheatKey(int key)
{
	if (Active && !pb::IsDemo() && pb::cheat_mode)
		MadCheatKey(toupper(key)); // the original compares virtual key codes (upper case)
}
