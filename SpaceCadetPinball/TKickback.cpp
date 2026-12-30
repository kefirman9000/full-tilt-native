#include "pch.h"
#include "TKickback.h"
#include "pb.h"


#include "control.h"
#include "loader.h"
#include "maths.h"
#include "render.h"
#include "timer.h"
#include "TPinballTable.h"

TKickback::TKickback(TPinballTable* table, int groupIndex): TCollisionComponent(table, groupIndex, true)
{
	MessageField = 0;
	Timer = 0;
	KickActiveFlag = 0;
	TimerTime = 0.7f;
	TimerTime2 = 0.1f;
	Threshold = 1000000000.0f;
}

int TKickback::Message(MessageCode code, float value)
{
	if (pb::Ft1Engine)
	{
		// 15:52b0: 76 disarms it; 75, 1011 and 1026 arm it again, end a kick and show its first picture
		switch (code)
		{
		case MessageCode::Ft1Deactivate:
			Ft1Disarmed = 1;
			break;
		case MessageCode::Ft1Activate:
		case MessageCode::SetTiltLock:
		case MessageCode::Reset:
			Ft1Disarmed = 0;
			KickActiveFlag = 0;
			Threshold = 1000000000.0;
			if (Timer)
				timer::kill(Timer);
			Timer = 0;
			SpriteSet(0);
			break;
		default:
			break;
		}
		return 0;
	}
	if (code == MessageCode::Ft1Activate || code == MessageCode::Ft1Deactivate) // Full Tilt 1 codes 75 / 76
	{
		ActiveFlag = code == MessageCode::Ft1Activate;
		return 0;
	}
	if ((code == MessageCode::SetTiltLock || code == MessageCode::Reset) && Timer)
	{
		timer::kill(Timer);
		SpriteSet(-1);
		Timer = 0;
		KickActiveFlag = 0;
		Threshold = 1000000000.0;
	}
	return 0;
}

void TKickback::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance,
                          TEdgeSegment* edge)
{
	if (PinballTable->TiltLockFlag)
	{
		maths::basic_collision(ball, nextPosition, direction, Elasticity, Smoothness, 0.0,
		                       Boost);
	}
	else if (pb::Ft1Engine)
	{
		// 15:4fdf: armed on the first touch unless disarmed; a kick plays the hard hit sound and starts the second
		// timer at once
		if (!Ft1Disarmed && !KickActiveFlag)
		{
			KickActiveFlag = 1;
			Timer = timer::set(TimerTime, this, Ft1Armed);
		}
		if (DefaultCollision(ball, nextPosition, direction))
		{
			loader::play_sound(HardHitSoundId, this, "TKickback");
			KickActiveFlag = 0;
			if (Timer)
				timer::kill(Timer);
			Timer = timer::set(TimerTime2, this, Ft1Done);
		}
	}
	else
	{
		if (!KickActiveFlag)
		{
			Threshold = 1000000000.0;
			KickActiveFlag = 1;
			Timer = timer::set(TimerTime, this, TimerExpired);
		}
		if (DefaultCollision(ball, nextPosition, direction))
			KickActiveFlag = 0;
	}
}

void TKickback::Ft1Armed(int timerId, void* caller)
{
	// 15:5085: the kick goes off at the next touch; second picture; the second timer
	auto kick = static_cast<TKickback*>(caller);
	kick->Threshold = 0.0;
	kick->SpriteSet(1);
	kick->Timer = timer::set(kick->TimerTime2, kick, Ft1Done);
}

void TKickback::Ft1Done(int timerId, void* caller)
{
	// 15:5196: first picture, no kick until armed again; the rules hear it (FT1 70) when the kick went off
	auto kick = static_cast<TKickback*>(caller);
	kick->SpriteSet(0);
	kick->Timer = 0;
	kick->Threshold = 1000000000.0;
	if (!kick->KickActiveFlag)
		control::handler(MessageCode::ControlTimerExpired, kick);
	kick->KickActiveFlag = 0;
}

void TKickback::TimerExpired(int timerId, void* caller)
{
	auto kick = static_cast<TKickback*>(caller);

	if (kick->KickActiveFlag)
	{
		kick->Threshold = 0.0;
		kick->Timer = timer::set(kick->TimerTime2, kick, TimerExpired);
		loader::play_sound(kick->HardHitSoundId, kick, "TKickback");
		kick->SpriteSet(1);
	}
	else
	{
		kick->SpriteSet(0);
		kick->Timer = 0;
		control::handler(MessageCode::ControlTimerExpired, kick);
	}
}
