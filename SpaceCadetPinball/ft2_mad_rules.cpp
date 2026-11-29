// Mad Scientist rules, translated from mad.exe mad\src\control.cpp (see ft2_mad_rules.h).
//
// Conventions as ft2_hero.cpp / ft2_alien_rules.cpp: each function carries its original address, data globals keep
// their address in their name, messages are written in Full Tilt 2 numbers through Msg() (ft2/ft1_engine.md).
// Translated so far: 0x42c500 - 0x42cf50 (the rest follows in address order).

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
		case 1024: return MessageCode::PlayerChanged;
		case 1026: return MessageCode::Reset;
		default:
			if (code < 30 || code >= 1000)
				return static_cast<MessageCode>(code);
			ftlog::Line("Mad Scientist rules: FT2 message " + std::to_string(code) + " not mapped yet");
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

	// A light group's FT2 message. TODO(engine): decode Full Tilt 2's light group class; until then 32 / 33 chase
	// forward / backward (value = step), 40 stop, 41 start, as read from the rules' use of them.
	void GroupMsg(component_tag_base& tag, int code, float value)
	{
		auto comp = tag.GetComponent();
		if (!comp)
			return;
		switch (code)
		{
		case 32: comp->Message(MessageCode::TLightGroupOffsetAnimationForward, value); break;
		case 33: comp->Message(MessageCode::TLightGroupOffsetAnimationBackward, value); break;
		case 40: comp->Message(MessageCode::TLightGroupReset, value); break;
		case 41: break; // start: the next chase message starts it
		default: comp->Message(Ft2Code(code), value); break;
		}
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
}
