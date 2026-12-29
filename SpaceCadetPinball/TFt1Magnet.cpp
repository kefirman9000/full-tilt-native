#include "pch.h"
#include "pb.h"
#include "TFt1Magnet.h"

#include "control.h"
#include "TBall.h"
#include "timer.h"

TFt1Magnet::TFt1Magnet(TPinballTable* table, int groupIndex) : TKickout(table, groupIndex, true)
{
	BallCaputeredFlag = 0; // +0x68: the pull is on
}

int TFt1Magnet::Message(MessageCode code, float value)
{
	switch (code)
	{
	case MessageCode::Ft1Activate: // FT1 75
		ActiveFlag = 1;
		break;
	// Full Tilt 1 15:602b; Full Tilt 2 (Alien.exe 0x41d9f4, its codes + 2: 77 on, 78 off) has the same cases.
	// Neither has a game over case
	case MessageCode::Ft1Deactivate: // FT1 76
	case MessageCode::SetTiltLock:   // FT1 1011
	case MessageCode::PlayerChanged: // FT1 1022: the base part's handling, then 76
	case MessageCode::Reset:         // FT1 1026
		if (Timer)
			timer::kill(Timer);
		Timer = 0;
		ActiveFlag = 0;
		BallCaputeredFlag = 0;
		break;
	default:
		break;
	}
	return 0;
}

void TFt1Magnet::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance,
                           TEdgeSegment* edge)
{
	ball->Position.X = nextPosition->X;
	ball->Position.Y = nextPosition->Y;
	ball->RayMaxDistance -= distance;
	ball->not_again(edge);
	BallCaputeredFlag = 1;
	if (Timer)
		timer::kill(Timer);
	Timer = timer::set(HoldTime, this, HoldExpired);
	control::handler(MessageCode::ControlCollision, this);
}

void TFt1Magnet::HoldExpired(int timerId, void* caller)
{
	auto magnet = static_cast<TFt1Magnet*>(caller);
	magnet->BallCaputeredFlag = 0;
	magnet->Timer = 0;
	control::handler(MessageCode::ControlTimerExpired, magnet);
}
