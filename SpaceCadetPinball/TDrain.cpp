#include "pch.h"
#include "rumble.h"
#include "TDrain.h"
#include "pb.h"


#include "control.h"
#include "loader.h"
#include "TBall.h"
#include "timer.h"
#include "TPinballTable.h"

TDrain::TDrain(TPinballTable* table, int groupIndex) : TCollisionComponent(table, groupIndex, true)
{
	Timer = 0;
	TimerTime = *loader::query_float_attribute(groupIndex, 0, 407);
}

int TDrain::Message(MessageCode code, float value)
{
	// Full Tilt 1 (15:9462): 1011 SetTiltLock stops the drain's timer only; 1026 Reset also clears the table's
	// ball-in-drain flag (+0x5a); 1022 PlayerChanged has the base part's handling only (TPinballComponent::Ft1Message)
	if (pb::Ft1Engine && code == MessageCode::SetTiltLock)
	{
		if (Timer)
		{
			timer::kill(Timer);
			Timer = 0;
		}
		return 0;
	}
	if (code == MessageCode::Reset)
	{
		if (Timer)
		{
			timer::kill(Timer);
			Timer = 0;
		}
		PinballTable->BallInDrainFlag = 0;
	}
	return 0;
}

void TDrain::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge)
{
	ball->Disable();
	rumble::Pulse(0.5f, 0.25f, 220);
	--PinballTable->MultiballCount;
	if (PinballTable->MultiballCount <= 0)
	{
		PinballTable->MultiballCount = 0;
		PinballTable->BallInDrainFlag = 1;
		Timer = timer::set(TimerTime, this, TimerCallback);
	}
	control::handler(MessageCode::ControlCollision, this);
}

void TDrain::TimerCallback(int timerId, void* caller)
{
	auto drain = static_cast<TDrain*>(caller);
	control::handler(MessageCode::ControlTimerExpired, drain);
}
