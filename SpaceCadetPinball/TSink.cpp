#include "pch.h"
#include "TSink.h"


#include "control.h"
#include "loader.h"
#include "pb.h"
#include "render.h"
#include "TPinballTable.h"
#include "TBall.h"
#include "TDrain.h"
#include "timer.h"

TSink::TSink(TPinballTable* table, int groupIndex) : TCollisionComponent(table, groupIndex, true)
{
	visualStruct visual{};

	MessageField = 0;
	loader::query_visual(groupIndex, 0, &visual);
	BallThrowDirection = visual.Kicker.ThrowBallDirection;
	ThrowAngleMult = visual.Kicker.ThrowBallAngleMult;
	ThrowSpeedMult1 = visual.Kicker.Boost;
	ThrowSpeedMult2 = visual.Kicker.ThrowBallMult * 0.01f;
	SoundIndex4 = visual.SoundIndex4;
	SoundIndex3 = visual.SoundIndex3;
	auto floatArr = loader::query_float_attribute(groupIndex, 0, 601);
	BallPosition.X = floatArr[0];
	BallPosition.Y = floatArr[1];
	if (pb::FT2Table)
	{
		// Space Cadet's sinks all put the ball out on the playfield; Full Tilt's can be on a ramp or an upper level
		// (Skulduggery's a_sink8, Dragon's Keep's sinks 10-19, Captain Hero's 07-13, Mad Scientist's teleporters)
		auto layer = loader::query_float_attribute(groupIndex, 0, 1301);
		EjectMask = layer ? 1 << static_cast<int>(floor(layer[0])) : visual.CollisionGroup;
		if (!EjectMask)
			EjectMask = 1;
		EjectZ = floatArr[3];
	}
	TimerTime = *loader::query_float_attribute(groupIndex, 0, 407);
	if (pb::FT2FullScreen)
		if (auto speed = loader::query_float_attribute(groupIndex, 0, 401))
			MaxCatchSpeed = speed[0];
}

int TSink::Message(MessageCode code, float value)
{
	switch (code)
	{
	case MessageCode::TSinkResetTimer:
		if (value < 0.0f)
			value = TimerTime;
		EjectTag = Ft2NextEjectTag;
		Ft2NextEjectTag = 0;
		timer::set(value, this, TimerExpired);
		break;
	case MessageCode::PlayerChanged:
		timer::kill(TimerExpired);
		PlayerMessagefieldBackup[PinballTable->CurrentPlayer] = MessageField;
		MessageField = PlayerMessagefieldBackup[static_cast<int>(floor(value))];
		break;
	case MessageCode::Reset:
		{
			timer::kill(TimerExpired);
			MessageField = 0;
			for (auto &msgBackup : PlayerMessagefieldBackup)
				msgBackup = 0;
			break;
		}
	default:
		break;
	}
	return 0;
}

void TSink::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge)
{
	if (PinballTable->TiltLockFlag)
	{
		PinballTable->Drain->Collision(ball, nextPosition, direction, distance, edge);
	}
	else if (ball->Speed > MaxCatchSpeed)
	{
		// too fast: it rolls over (Alien Daze's corn field sinks)
		ball->Position.X = nextPosition->X;
		ball->Position.Y = nextPosition->Y;
		ball->RayMaxDistance -= distance;
		ball->not_again(edge);
	}
	else
	{
		ball->Disable();
		loader::play_sound(SoundIndex4, ball, "TSink1");
		control::handler(MessageCode::ControlCollision, this);
	}
}

void TSink::TimerExpired(int timerId, void* caller)
{
	auto sink = static_cast<TSink*>(caller);
	auto table = sink->PinballTable;
	if (table->BallCountInRect(sink->BallPosition, table->CollisionCompOffset * 2.0f))
	{
		timer::set(0.5f, sink, TimerExpired);
	}
	else 
	{
		auto ball = table->AddBall(sink->BallPosition);
		assertm(ball, "Failure to create ball in sink");
		ball->CollisionDisabledFlag = true;
		sink->PlaceEjectedBall(ball);
		ball->throw_ball(&sink->BallThrowDirection, sink->ThrowAngleMult, sink->ThrowSpeedMult1,
			sink->ThrowSpeedMult2);
		if (sink->SoundIndex3)
			loader::play_sound(sink->SoundIndex3, ball, "TSink2");
	}
}

int TSink::Ft2NextEjectTag = 0;

void TSink::PlaceEjectedBall(TBall* ball) const
{
	ball->CollisionMask = EjectMask;
	ball->Ft2Tag = EjectTag;
	ball->Position.Z = ball->Radius + EjectZ;
}
