// New York's rules (see newyork.h). Each routine names the script routine it comes from. The script's timers keep
// their intervals; its option menus, credits and match (never called there) are left out: the game is on free play.

#include "pch.h"
#include "newyork.h"

#include "control.h"
#include "ft_log.h"
#include "loader.h"
#include "pb.h"
#include "timer.h"
#include "TBall.h"
#include "TLight.h"
#include "TLightGroup.h"
#include "TPinballComponent.h"
#include "TPinballTable.h"
#include "TPlunger.h"
#include "TPopupTarget.h"
#include "TTextBox.h"

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace
{
	constexpr int BallsPerGame = 5;
	constexpr float MotorTick = 0.135f; // ScoreMotorTimer, AddScoreTimer
	constexpr float ReelTick = 0.02f; // the backglass file's ReelRollingInterval; four to a digit
	const int Replays[] = {52000, 70000}; // Replay1Table(1), Replay2Table(1); the third is out of reach (999000)

	struct Lamp
	{
		TLight* Light = nullptr;
		bool On = false;           // the script's state
		bool WithBumpers = false;  // the script's ResetLights: dark while the bumpers' lamps are off
		int Shown = -1;
	};

	TPinballTable* Table = nullptr;
	std::map<std::string, Lamp> Lamps;
	std::map<std::string, TPinballComponent*> Parts;
	std::map<std::string, int> Sounds;
	std::map<int, std::vector<int>> Recordings; // sound -> all its recordings

	bool InProgress, Tilted, BumpersLit;
	int QueuedScore, MotorMode, MotorPosition;
	bool MotorRunning;
	int BonusCounter, BonusCountdown, BonusMultiplier, BonusStepper;
	bool BonusInHole; // ScoreBonus2: the hole scores the bonus while the ball is held
	int AlternatingRelay;
	bool LettersDone, DropsDone, ShootAgain;
	int LeftTargets, RightTargets;
	bool DrainPending;
	int MotorTimer, BonusTimer, HoleTimer, DelayTimer, SoundTimer, TiltTimer;
	int TiltCount;

	struct Reel
	{
		int Position = -1, Target = 0; // in quarters of a digit
	} Reels[2][5];
	int ReelTimer;

	void Play(const char* name)
	{
		auto it = Sounds.find(name);
		if (it != Sounds.end())
			loader::play_sound(it->second, nullptr, "newyork");
	}

	void Note(const std::string& what) // FT2_DEBUG=1: the course of the game in the log
	{
		if (pb::DevDebug)
			ftlog::Line("New York: " + what + " (player " + std::to_string(Table->CurrentPlayer + 1) + ", score " +
			            std::to_string(Table->CurScore) + ")");
	}

	void Start(int& id, float seconds, void (*callback)(int, void*))
	{
		if (id)
			timer::kill(id);
		id = timer::set(seconds, &id, callback);
	}

	void Stop(int& id)
	{
		if (id)
			timer::kill(id);
		id = 0;
	}

	// ---- lamps ----

	void ShowLamps(bool force = false)
	{
		for (auto& entry : Lamps)
		{
			auto& lamp = entry.second;
			if (!lamp.Light)
				continue;
			bool shown = lamp.On && !Tilted && (BumpersLit || !lamp.WithBumpers);
			if (!force && lamp.Shown == static_cast<int>(shown))
				continue;
			lamp.Shown = shown;
			lamp.Light->Message(shown ? MessageCode::TLightResetAndTurnOn : MessageCode::TLightResetAndTurnOff, 0.0f);
		}
	}

	void Set(const char* name, bool on)
	{
		Lamps[name].On = on;
	}

	bool On(const char* name)
	{
		return Lamps[name].On;
	}

	void SetBonusLamp(int thousands, bool on)
	{
		Set(("Bonus" + std::to_string(thousands * 1000)).c_str(), on);
	}

	void Bumpers(bool lit) // BumpersOn / BumpersOff
	{
		BumpersLit = lit;
	}

	void Picture(const std::string& name, int index)
	{
		auto it = Parts.find(name);
		if (it != Parts.end())
			it->second->SpriteSet(index);
	}

	void ShowReel(int player, int k)
	{
		auto name = "Reel" + std::to_string(player + 1) + "_" + std::to_string(k);
		auto part = Parts.find(name);
		// tables converted before 0.15.1 have the ten digits only
		bool whole = part != Parts.end() && part->second->ListBitmap && part->second->ListBitmap->size() < 40;
		Picture(name, whole ? Reels[player][k].Position / 4 : Reels[player][k].Position);
	}

	void TurnReels(int, void*) // a quarter of a digit at a time
	{
		ReelTimer = 0;
		bool turning = false;
		for (int player = 0; player < 2; player++)
			for (int k = 0; k < 5; k++)
			{
				auto& reel = Reels[player][k];
				if (reel.Position == reel.Target)
					continue;
				reel.Position = reel.Position < 0 ? reel.Target : (reel.Position + 1) % 40;
				turning |= reel.Position != reel.Target;
				ShowReel(player, k);
			}
		if (turning)
			Start(ReelTimer, ReelTick, TurnReels);
	}

	int PlayerScore(int player)
	{
		return player == Table->CurrentPlayer ? Table->CurScore : Table->PlayerScores[player].Score;
	}

	int BallInPlay()
	{
		return std::min(BallsPerGame, Table->MaxBallCount - Table->BallCount + 1);
	}

	void ShowBackglass()
	{
		for (int player = 0; player < 2; player++)
		{
			// five reels: they turn over at 100,000
			auto score = PlayerScore(player) % 100000;
			for (int k = 4; k >= 0; k--, score /= 10)
				Reels[player][k].Target = score % 10 * 4;
			Picture("PlayerUp" + std::to_string(player + 1), InProgress && Table->CurrentPlayer == player ? 0 : -1);
			Picture("CanPlay" + std::to_string(player + 1), InProgress && Table->PlayerCount == player + 1 ? 0 : -1);
		}
		if (!ReelTimer)
			TurnReels(0, nullptr);
		Picture("BallInPlay", InProgress ? BallInPlay() - 1 : -1);
		Picture("GameOver", InProgress ? -1 : 0);
		Picture("Tilt", Tilted ? 0 : -1);
	}

	void ShowStatus()
	{
		if (!pb::InfoTextBox || !InProgress)
			return;
		char text[80];
		if (Table->PlayerCount > 1)
			snprintf(text, sizeof text, "Player %d - Ball %d", Table->CurrentPlayer + 1, BallInPlay());
		else
			snprintf(text, sizeof text, "Ball %d of %d", BallInPlay(), BallsPerGame);
		pb::InfoTextBox->Clear();
		pb::InfoTextBox->Display(text, -1.0f);
	}

	void Say(const char* text)
	{
		if (pb::MissTextBox && pb::MissTextBox != pb::InfoTextBox)
			pb::MissTextBox->Display(text, 3.0f);
	}

	// ---- scoring ----

	void AddSpecial(const char* why) // on this add-a-ball machine a special is another ball
	{
		Note(why);
		Play("snd_knocker");
		ShootAgain = true;
		Set("ShootAgainLight", true);
		Say(why);
	}

	void PlayChime(int value)
	{
		// two recordings of each, in turn
		static std::map<int, bool> second;
		second[value] = !second[value];
		Play(("snd_chime" + std::to_string(value) + (second[value] ? "" : "b")).c_str());
	}

	void AddScore(int points) // AddScore2
	{
		if (Tilted || !InProgress)
			return;
		int before = Table->CurScore;
		Table->AddScore(points);
		int after = Table->CurScore;
		// the replay scores count again after every 100,000
		for (int from = before, to = after; to > 0; from -= 100000, to -= 100000)
		{
			bool paid = false;
			for (auto replay : Replays)
				if (from < replay && to >= replay)
				{
					AddSpecial("Score award: extra ball");
					paid = true;
					break;
				}
			if (paid)
				break;
		}
		// a chime for every reel that moves
		int a = before / 10, b = after / 10;
		for (auto chime : {10, 100, 1000, 1000})
		{
			if (a % 10 != b % 10)
				PlayChime(chime);
			a /= 10;
			b /= 10;
		}
	}

	void ToggleAlternatingRelay()
	{
		AlternatingRelay = (AlternatingRelay + 1) % 3;
		Set("CenterDoubleBonus", AlternatingRelay == 0 && DropsDone);
		Set("CenterExtraBall", AlternatingRelay == 1 && LettersDone);
		Set("CenterSpecial", AlternatingRelay == 2 && LettersDone && DropsDone);
	}

	void QueueScore(int points) // SetMotor: points that come while the score motor turns are lost
	{
		if (!MotorRunning && InProgress)
			QueuedScore += points;
	}

	void RunMotor(int points) // SetMotor2: the score motor scores 2 to 5 times in a row
	{
		if (MotorRunning || !InProgress)
			return;
		int unit = points >= 1000 ? 1000 : points >= 100 ? 100 : 10;
		if (points == unit)
		{
			AddScore(points);
			Bumpers(true);
			return;
		}
		MotorRunning = true;
		MotorMode = unit;
		MotorPosition = points / unit;
		if (points == 500)
			ToggleAlternatingRelay();
		Bumpers(false);
	}

	void MotorTimerExpired(int, void*) // ScoreMotorTimer_Timer, then AddScoreTimer_Timer
	{
		MotorTimer = timer::set(MotorTick, nullptr, MotorTimerExpired);
		if (MotorPosition > 0)
		{
			AddScore(MotorMode);
			if (--MotorPosition == 0)
			{
				MotorRunning = false;
				Bumpers(true);
			}
		}
		if (!MotorRunning && InProgress)
			for (int points : {5000, 4000, 3000, 2000, 1000, 500, 400, 300, 200, 100, 50, 40, 30, 20, 10})
				if (QueuedScore >= points)
				{
					QueuedScore -= points;
					RunMotor(points);
					break;
				}
		ShowLamps();
		ShowBackglass();
	}

	void IncreaseBonus()
	{
		if (BonusCounter == 15)
			return;
		if (BonusCounter > 0 && BonusCounter < 10)
			SetBonusLamp(BonusCounter, false);
		else if (BonusCounter > 10)
			SetBonusLamp(BonusCounter - 10, false);
		BonusCounter++;
		if (BonusCounter > 10)
			SetBonusLamp(10, true);
		SetBonusLamp(BonusCounter > 10 ? BonusCounter - 10 : BonusCounter, true);
	}

	// ---- balls ----

	void RaiseTargets() // ResetDrops
	{
		for (int n = 1; n <= 8; n++)
		{
			auto target = dynamic_cast<TPopupTarget*>(Parts["sw" + std::to_string(n)]);
			if (target)
				target->Message(MessageCode::TPopupTargetEnable, 0.0f);
		}
		LeftTargets = RightTargets = 0;
	}

	void ResetBall() // ResetBalls, ResetBallDrops
	{
		RaiseTargets();
		for (int k = 1; k <= 10; k++)
			SetBonusLamp(k, false);
		BonusCounter = 0;
		for (auto name : {"LeftInlaneLightA", "LeftInlaneLightB", "MiddleLightA", "MiddleLightE", "RightInlaneLightD",
		                  "RightInlaneLightE", "UpperLightB", "UpperLightC", "UpperLightD"})
			Set(name, true);
		for (auto name : {"StarLight1", "StarLight2", "StarLight3", "StarLight4", "StarLight5"})
			Set(name, false);
		for (auto name : {"Bumper1Light", "Bumper2Light", "Bumper3Light", "KickLight1"})
			Set(name, true);
		LettersDone = DropsDone = false;
		// the bonus counts double on the last ball
		BonusMultiplier = BallInPlay() == BallsPerGame ? 2 : 1;
		Set("DoubleBonus", BonusMultiplier == 2);
		Tilted = DrainPending = false;
		Stop(TiltTimer);
		TiltCount = 0;
		if (Table->TiltLockFlag)
			Table->Message(MessageCode::ClearTiltLock, 0.0f);
		Bumpers(true);
		ShowLamps(true);
		ShowBackglass();
		ShowStatus();
		Note("ball " + std::to_string(BallInPlay()));
	}

	void StartBallSound(int, void*)
	{
		SoundTimer = 0;
		Play("snd_newball");
	}

	void NextBall(int, void*) // nextball
	{
		DelayTimer = 0;
		if (!InProgress)
			return;
		if (ShootAgain)
		{
			ShootAgain = false;
			Set("ShootAgainLight", false);
			Say("Same player shoots again");
		}
		else
		{
			Table->ChangeBallCount(Table->BallCount - 1);
			bool last = Table->CurrentPlayer + 1 >= Table->PlayerCount;
			if (last && Table->BallCount <= 0)
			{
				Note("game over");
				Play("snd_gameover");
				InProgress = false;
				MotorRunning = false;
				QueuedScore = MotorPosition = 0;
				for (auto& lamp : Lamps)
					lamp.second.On = false;
				Tilted = false;
				ShowLamps(true);
				ShowBackglass();
				Table->Message(MessageCode::GameOver, 0.0f);
				pb::chk_highscore();
				return;
			}
			if (Table->PlayerCount > 1)
				Table->Message(MessageCode::SwitchToNextPlayer, 0.0f);
			Play("snd_nextplayer");
			if (last)
				Start(SoundTimer, 0.25f, StartBallSound);
		}
		ResetBall();
		if (Table->Plunger)
			Table->Plunger->Message(MessageCode::PlungerStartFeedTimer, 0.0f);
	}

	void ReleaseHole() // CenterKicker_Timer
	{
		if (auto hole = Parts["CenterKicker"])
			hole->Message(MessageCode::TKickoutRestartTimer, 0.5f);
	}

	// ScoreBonus_timer (the end of the ball) and ScoreBonus2_timer (in the hole: twice as much a step)
	void BonusStep(int, void*)
	{
		BonusTimer = 0;
		auto again = [] { Start(BonusTimer, BonusInHole ? BonusMultiplier == 1 ? 0.425f : 1.0f
		                                                : BonusMultiplier == 1 ? 0.15f : 0.425f, BonusStep); };
		if (++BonusStepper > 5 && BonusMultiplier == 1)
		{
			BonusStepper = 0; // a pause after every five, as the score motor makes
			again();
			return;
		}
		if (BonusCountdown <= 0)
		{
			if (BonusInHole)
				ReleaseHole();
			else
				Start(DelayTimer, 0.5f, NextBall);
			return;
		}
		RunMotor(1000 * BonusMultiplier * (BonusInHole ? 2 : 1));
		SetBonusLamp(BonusCountdown > 10 ? BonusCountdown - 10 : BonusCountdown, false);
		Play("snd_bonus");
		BonusCountdown--;
		if (BonusCountdown > 0)
			SetBonusLamp(BonusCountdown > 10 ? BonusCountdown - 10 : BonusCountdown, true);
		again();
	}

	void CountBonus(bool inHole) // AddBonus, AddBonusInBall
	{
		BonusStepper = 0;
		BonusCountdown = BonusCounter;
		BonusInHole = inHole;
		Note(std::string(inHole ? "bonus in the hole x" : "bonus x") + std::to_string(BonusMultiplier * (inHole ? 2 : 1)) + ": " + std::to_string(BonusCounter));
		bool slow = BonusMultiplier > 1;
		Start(BonusTimer, inHole ? slow ? 1.0f : 0.425f : slow ? 0.425f : 0.15f, BonusStep);
	}

	void EndBall(int, void*) // Pause4Bonustimer_timer
	{
		DelayTimer = 0;
		if (InProgress)
			CountBonus(false);
	}

	void HoleHeld(int, void*) // CenterKickerHold_Timer
	{
		HoleTimer = 0;
		if (MotorRunning)
		{
			Start(HoleTimer, 0.1f, HoleHeld);
			return;
		}
		Note("hole");
		QueueScore(1000);
		if (On("CenterDoubleBonus"))
		{
			// The script leaves the bonus as it was, so it is counted again at the end of the ball; its lamps have
			// gone out by then, as they do there
			CountBonus(true);
			return;
		}
		if (On("CenterExtraBall"))
		{
			ShootAgain = true;
			Set("ShootAgainLight", true);
			Say("Extra ball");
		}
		if (On("CenterSpecial"))
			AddSpecial("Special: extra ball");
		ReleaseHole();
	}

	// ---- parts ----

	void Rollover(std::initializer_list<const char*> letters, const char* star) // the lettered lanes
	{
		AddScore(100);
		for (auto letter : letters)
			Set(letter, false);
		Set(star, true);
		// CheckABC
		LettersDone = !On("MiddleLightA") && !On("UpperLightB") && !On("UpperLightC") && !On("UpperLightD") && !On("MiddleLightE");
		ToggleAlternatingRelay();
		Bumpers(true);
	}

	void Hit(const std::string& name)
	{
		if (Tilted || !InProgress)
			return;
		if (name.rfind("RubberScoreWall", 0) == 0)
			AddScore(10);
		else if (name.rfind("Bumper", 0) == 0)
			AddScore(100);
		else if (name.rfind("StarTrigger", 0) == 0)
		{
			if (On(("StarLight" + name.substr(11)).c_str()))
			{
				QueueScore(500);
				IncreaseBonus();
			}
			else
				AddScore(100);
		}
		else if (name == "TriggerLeftOutlane" || name == "TriggerRightOutlane")
		{
			QueueScore(500);
			IncreaseBonus();
		}
		else if (name == "TriggerTop1" || name == "TriggerLeftInlane2")
			Rollover({"UpperLightB", "LeftInlaneLightB"}, "StarLight4");
		else if (name == "TriggerTop2")
			Rollover({"UpperLightC"}, "StarLight1");
		else if (name == "TriggerTop3" || name == "TriggerRightInlane2")
			Rollover({"UpperLightD", "RightInlaneLightD"}, "StarLight5");
		else if (name == "TriggerLeftMiddle" || name == "TriggerLeftInlane")
			Rollover({"LeftInlaneLightA", "MiddleLightA"}, "StarLight2");
		else if (name == "TriggerRightMiddle" || name == "TriggerRightInlane")
			Rollover({"RightInlaneLightE", "MiddleLightE"}, "StarLight3");
		else if (name.rfind("sw", 0) == 0) // DTAction
		{
			(name[2] <= '4' ? LeftTargets : RightTargets)++;
			IncreaseBonus();
			QueueScore(500);
			if (LeftTargets == 4 && RightTargets == 4)
				DropsDone = true;
		}
		ShowLamps();
		ShowBackglass();
	}

	void NewGame()
	{
		Table->PlayerCount = std::min(Table->PlayerCount, 2);
		// the engine's own light show is not this machine's
		Table->LightGroup->Message(MessageCode::TLightGroupReset, 0.0f);
		for (auto id : {&BonusTimer, &HoleTimer, &DelayTimer, &SoundTimer, &TiltTimer})
			Stop(*id);
		InProgress = true;
		Note("new game, players " + std::to_string(Table->PlayerCount));
		Tilted = MotorRunning = ShootAgain = false;
		QueuedScore = MotorPosition = 0;
		AlternatingRelay = 1;
		for (auto name : {"ShootAgainLight", "CenterDoubleBonus", "CenterExtraBall", "CenterSpecial"})
			Set(name, false);
		ResetBall();
	}
}

bool newyork::Link(TPinballTable* table)
{
	Clear();
	Table = table;
	table->MaxBallCount = BallsPerGame;
	for (auto part : table->ComponentList)
	{
		if (!part->GroupName)
			continue;
		Parts[part->GroupName] = part;
		if (auto light = dynamic_cast<TLight*>(part))
			Lamps[part->GroupName].Light = light;
	}
	for (auto name : {"CenterDoubleBonus", "CenterExtraBall", "CenterSpecial", "StarLight1", "StarLight2", "StarLight3",
	                  "StarLight4", "StarLight5", "Bumper1Light", "Bumper2Light", "Bumper3Light", "KickLight1"})
		Lamps[name].WithBumpers = true;
	for (auto name : {"snd_newball1", "snd_newball", "snd_nextplayer", "snd_gameover", "snd_drain", "snd_chime10",
	                  "snd_chime100", "snd_chime1000", "snd_chime10b", "snd_chime100b", "snd_chime1000b", "snd_bonus", "snd_knocker",
	                  "snd_nudge", "snd_wood"})
	{
		auto group = loader::query_handle(name);
		if (group > 0)
			Sounds[name] = loader::get_sound_id(group);
	}
	// the script picks a recording at random (snd_drain, snd_drain_2, snd_drain_3 ...)
	for (auto name : {"flipup_l", "flipup_r", "flipdown_l", "flipdown_r", "bumper1", "bumper2", "bumper3", "feed", "drain",
	                  "saucer_in", "target", "targetreset", "rubber", "metal", "wood", "gate", "nudge"})
	{
		std::vector<int> all;
		for (int n = 1; n < 20; n++)
		{
			auto group = loader::query_handle((std::string("snd_") + name + (n > 1 ? "_" + std::to_string(n) : "")).c_str());
			if (group <= 0)
				break;
			all.push_back(loader::get_sound_id(group));
		}
		if (all.size() > 1)
			Recordings[all[0]] = all;
	}
	for (auto& lamp : Lamps)
		if (!lamp.second.Light)
			ftlog::Line("New York rules: lamp missing on the table: " + lamp.first);
	ShowBackglass();
	return true;
}

void newyork::Clear()
{
	for (auto id : {&MotorTimer, &BonusTimer, &HoleTimer, &DelayTimer, &SoundTimer, &TiltTimer, &ReelTimer})
	{
		if (Table)
			Stop(*id);
		*id = 0;
	}
	Table = nullptr;
	Lamps.clear();
	Parts.clear();
	Sounds.clear();
	Recordings.clear();
	for (auto& player : Reels)
		for (auto& reel : player)
			reel = Reel();
	InProgress = Tilted = MotorRunning = BonusInHole = LettersDone = DropsDone = ShootAgain = DrainPending = false;
	BumpersLit = true;
	QueuedScore = MotorMode = MotorPosition = BonusCounter = BonusCountdown = BonusStepper = 0;
	LeftTargets = RightTargets = AlternatingRelay = 0;
	BonusMultiplier = 1;
}

int newyork::Recording(int soundIndex, TPinballComponent* source)
{
	auto it = Recordings.find(soundIndex);
	if (it == Recordings.end())
		return soundIndex;
	auto& all = it->second;
	auto ball = dynamic_cast<TBall*>(source);
	auto wood = Sounds.find("snd_wood");
	if (ball && wood != Sounds.end() && wood->second == soundIndex && all.size() == 9)
	{
		// RandomSoundWall: Wall_Hit_1-9 by the ball's speed, in Visual Pinball's units per 10 ms
		auto speed = ball->Speed / (0.012f * 100.0f);
		static const int hard[] = {1, 2, 5, 7, 9}, medium[] = {3, 4, 6, 8}, soft[] = {4, 6, 8};
		auto n = speed > 16 ? hard[std::rand() % 5] : speed >= 6 ? medium[std::rand() % 4] : soft[std::rand() % 3];
		return all[n - 1];
	}
	return all[std::rand() % all.size()];
}

static void TiltTimerExpired(int, void*) // TiltTimer_Timer
{
	TiltTimer = 0;
	if (TiltCount > 0 && --TiltCount > 0)
		Start(TiltTimer, 0.5f, TiltTimerExpired);
}

void newyork::Nudged() // SoundNudgeLeft, SoundNudgeRight, SoundNudgeCenter, TiltIt
{
	if (!Table)
		return;
	Play("snd_nudge");
	Note("nudge");
	if (++TiltCount == 3 && InProgress)
		Table->tilt(pb::time_now); // SetTiltLock comes back to TableHandler
	else
		Start(TiltTimer, 0.5f, TiltTimerExpired);
}

bool newyork::Handle(MessageCode code, TPinballComponent* cmp)
{
	if (!Table)
		return false;
	if (!cmp || !cmp->GroupName)
		return true;
	std::string name = cmp->GroupName;
	if (name == "Drain")
	{
		if (code == MessageCode::ControlCollision && InProgress && !DrainPending && Table->MultiballCount == 0)
		{
			DrainPending = true;
			Play("snd_drain");
			Start(DelayTimer, 1.5f, EndBall);
		}
	}
	else if (name == "CenterKicker")
	{
		if (code == MessageCode::ControlCollision) // the hole has caught the ball
		{
			if (Tilted || !InProgress)
				ReleaseHole();
			else
				Start(HoleTimer, 0.1f, HoleHeld);
		}
	}
	else if (code == MessageCode::ControlCollision)
		Hit(name);
	return true;
}

bool newyork::TableHandler(MessageCode code)
{
	if (!Table)
		return false;
	switch (code)
	{
	case MessageCode::NewGame:
		NewGame();
		if (!MotorTimer)
			MotorTimer = timer::set(MotorTick, nullptr, MotorTimerExpired);
		break;
	case MessageCode::StartGamePlayer1:
		Play("snd_newball1");
		ShowLamps(true); // the engine has just put every light out
		ShowStatus();
		break;
	case MessageCode::SetTiltLock: // TiltIt
		Tilted = true;
		Note("tilt");
		ShowLamps(true);
		ShowBackglass();
		break;
	default:
		break;
	}
	return true;
}
