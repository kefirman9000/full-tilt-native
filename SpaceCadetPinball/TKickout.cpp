#include "pch.h"
#include "TKickout.h"


#include "control.h"
#include "loader.h"
#include "pb.h"
#include "TBall.h"
#include "TCircle.h"
#include "timer.h"
#include "TPinballTable.h"
#include "TTableLayer.h"

TKickout::TKickout(TPinballTable* table, int groupIndex, bool someFlag): TCollisionComponent(
	table, groupIndex, false)
{
	visualStruct visual{};
	circle_type circle{};

	NotSomeFlag = !someFlag;
	if (!someFlag)
		ActiveFlag = 0;
	TimerTime1 = 1.5;
	TimerTime2 = 0.05f;
	MessageField = 0;
	Timer = 0;
	BallCaputeredFlag = 0;
	FieldMult = *loader::query_float_attribute(groupIndex, 0, 305);
	loader::query_visual(groupIndex, 0, &visual);
	SoftHitSoundId = visual.SoftHitSoundId;
	HardHitSoundId = visual.Kicker.HardHitSoundId;

	Circle.Center.X = visual.FloatArr[0];
	Circle.Center.Y = visual.FloatArr[1];
	auto reach = loader::query_float_attribute(groupIndex, 0, 306); // Full Tilt 1 magnets have none: 0.1 (15:5518)
	Circle.RadiusSq = (reach ? *reach : 0.1f) * visual.FloatArr[2];
	if (Circle.RadiusSq == 0.0f)
		Circle.RadiusSq = 0.001f;
	auto tCircle = new TCircle(this, &ActiveFlag, visual.CollisionGroup,
	                           reinterpret_cast<vector3*>(visual.FloatArr), Circle.RadiusSq);
	if (tCircle)
	{
		tCircle->place_in_grid(&AABB);
		EdgeList.push_back(tCircle);
	}

	Circle.RadiusSq = visual.FloatArr[2] * visual.FloatArr[2];
	auto zAttr = loader::query_float_attribute(groupIndex, 0, 408);
	// FT2: some kickouts have no attribute 408 at all (Captain Hero's magnet pockets s_kout06..10 in the open
	// playfield): they hold the ball where it rolls, so it stays in sight instead of sinking under the playfield
	CollisionBallSetZ = !zAttr ? 0.0f : (pb::FullTiltMode && !pb::FullTiltDemoMode ? zAttr[3] : zAttr[2]);
	KeepBallZ = !zAttr;
	ThrowSpeedMult2 = visual.Kicker.ThrowBallMult * 0.01f;
	BallThrowDirection = visual.Kicker.ThrowBallDirection;
	ThrowAngleMult = visual.Kicker.ThrowBallAngleMult;
	ThrowSpeedMult1 = visual.Kicker.Boost;
	if (pb::DevDebug)
		printf("FT2DBG kickout %s throw dir %.3f %.3f %.3f length %.3f speed %.1f\n", GroupName ? GroupName : "?",
		       BallThrowDirection.X, BallThrowDirection.Y, BallThrowDirection.Z,
		       std::sqrt(BallThrowDirection.X * BallThrowDirection.X + BallThrowDirection.Y * BallThrowDirection.Y +
		                 BallThrowDirection.Z * BallThrowDirection.Z), ThrowSpeedMult1);

	if (pb::DevDebug)
		printf("FT2DBG kickout %s at %.1f %.1f radius %.2f reach %.2f pull %.1f active %d notsome %d\n",
		       GroupName ? GroupName : "?", Circle.Center.X, Circle.Center.Y, std::sqrt(Circle.RadiusSq),
		       reach ? *reach : 0.1f, FieldMult, ActiveFlag, NotSomeFlag);

	circle.RadiusSq = Circle.RadiusSq;
	circle.Center.X = Circle.Center.X;
	circle.Center.Y = Circle.Center.Y;
	Field.ActiveFlag = &ActiveFlag;
	Field.CollisionComp = this;
	Field.CollisionGroup = visual.CollisionGroup;
	TTableLayer::edges_insert_circle(&circle, nullptr, &Field);
}

int TKickout::Message(MessageCode code, float value)
{
	switch (code)
	{
	case MessageCode::TKickoutRestartTimer:
		if (BallCaputeredFlag)
		{
			if (value < 0.0f)
				value = TimerTime1;
			Timer = timer::set(value, this, TimerExpired);
		}
		break;
	case MessageCode::SetTiltLock:
		if (NotSomeFlag)
			ActiveFlag = 0;
		break;
	case MessageCode::Ft1Activate: // Full Tilt 1 code 75 (15:5c23)
		ActiveFlag = 1;
		break;
	case MessageCode::Ft1Deactivate: // FT1 76: off, a ball it holds goes at once
		ActiveFlag = 0;
		if (BallCaputeredFlag)
		{
			if (Timer)
				timer::kill(Timer);
			Timer = 0;
			TimerExpired(0, this);
		}
		break;
	case MessageCode::Ft2KickoutDrop: // FT2 69 (mad.exe 0x41d80a): the ball falls through to another layer
		if (BallCaputeredFlag && Ball)
		{
			if (Timer)
				timer::kill(Timer);
			Timer = 0;
			BallCaputeredFlag = 0;
			Ball->CollisionComp = nullptr;
			Ball->CollisionDisabledFlag = false;
			Ball->Position.Z = OriginalBallZ;
			Ball->CollisionMask = 1 << static_cast<int>(value);
			Ball = nullptr;
		}
		break;
	case MessageCode::PlayerChanged: // Full Tilt 1 1022 (15:5cad): as the reset, the per-player state aside
		if (!pb::Ft1Engine)
			break;
		[[fallthrough]];
	case MessageCode::Reset:
		if (BallCaputeredFlag)
		{
			if (Timer)
				timer::kill(Timer);
			TimerExpired(0, this);
		}
		if (NotSomeFlag)
			ActiveFlag = 0;
		break;
	default:
		break;
	}

	return 0;
}

void TKickout::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge)
{
	if (!BallCaputeredFlag)
	{
		Ball = ball;
		Threshold = 1000000000.0;
		BallCaputeredFlag = 1;
		ball->CollisionComp = this;
		ball->Position.X = Circle.Center.X;
		ball->Position.Y = Circle.Center.Y;
		OriginalBallZ = ball->Position.Z;
		if (!KeepBallZ)
			ball->Position.Z = CollisionBallSetZ;
		ball->CollisionDisabledFlag = true;
		if (pb::DevDebug)
			printf("FT2DBG kickout %s captured ball (tick %d)\n", GroupName ? GroupName : "?", pb::time_ticks);
		if (PinballTable->TiltLockFlag)
		{
			Message(MessageCode::TKickoutRestartTimer, 0.1f);
		}
		else
		{
			loader::play_sound(SoftHitSoundId, ball, "TKickout1");
			control::handler(MessageCode::ControlCollision, this);
		}
	}
	else
	{
		ball->Position.X = nextPosition->X;
		ball->Position.Y = nextPosition->Y;
		ball->RayMaxDistance -= distance;
		ball->not_again(edge);
	}
}

int TKickout::FieldEffect(TBall* ball, vector2* dstVec)
{
	vector2 direction{};

	// A switched-off kickout (FT2 rules close some until a mode lights them) lets the ball roll over it; its pull
	// held the ball at its center for ever otherwise
	if (BallCaputeredFlag || (pb::FT2Table && !ActiveFlag))
		return 0;
	direction.X = Circle.Center.X - ball->Position.X;
	direction.Y = Circle.Center.Y - ball->Position.Y;
	if (direction.Y * direction.Y + direction.X * direction.X > Circle.RadiusSq)
		return 0;
	maths::normalize_2d(direction);
	dstVec->X = direction.X * FieldMult - ball->Direction.X * ball->Speed;
	dstVec->Y = direction.Y * FieldMult - ball->Direction.Y * ball->Speed;
	return 1;
}

void TKickout::TimerExpired(int timerId, void* caller)
{
	auto kick = static_cast<TKickout*>(caller);
	if (kick->BallCaputeredFlag)
	{
		kick->BallCaputeredFlag = 0;
		kick->Timer = timer::set(kick->TimerTime2, kick, ResetTimerExpired);
		if (kick->Ball)
		{		
			if (pb::DevDebug)
				printf("FT2DBG kickout %s ejects ball (tick %d)\n", kick->GroupName ? kick->GroupName : "?",
				       pb::time_ticks);
			loader::play_sound(kick->HardHitSoundId, kick->Ball, "TKickout2");
			kick->Ball->Position.Z = kick->OriginalBallZ;
			auto dir = kick->BallThrowDirection;
			auto angleMult = kick->ThrowAngleMult;
			auto speed = kick->ThrowSpeedMult1;
			if (pb::FT2Table && std::fabs(dir.X) < 0.0001f && std::fabs(dir.Y) < 0.0001f)
			{
				// No eject direction in the data (Alien Daze's stun kickout: its 410 line starts and ends at the
				// pocket, the original pops the ball straight up): roll it out downhill toward the flippers, with
				// some spread, at a moderate speed, instead of holding it in the pocket
				for (auto component : kick->PinballTable->ComponentList)
					if (auto layer = dynamic_cast<TTableLayer*>(component))
					{
						auto len = std::sqrt(layer->GraityDirX * layer->GraityDirX + layer->GraityDirY * layer->GraityDirY);
						if (len > 0)
							dir = {layer->GraityDirX / len, layer->GraityDirY / len, 0.0f};
						break;
					}
				angleMult = 0.7f;
				speed = std::min(speed, kick->Ball->Radius * 40.0f);
			}
			kick->Ball->throw_ball(&dir, angleMult, speed, kick->ThrowSpeedMult2);
			kick->ActiveFlag = 0;
			kick->Ball = nullptr;
		}
	}
}

void TKickout::ResetTimerExpired(int timerId, void* caller)
{
	auto kick = static_cast<TKickout*>(caller);
	if (!kick->NotSomeFlag)
		kick->ActiveFlag = 1;
	kick->Timer = 0;
}
