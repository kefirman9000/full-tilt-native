#include "pch.h"
#include "vpx_rules.h"
#include "options.h"
#include "TFlipperEdge.h"


#include "pb.h"
#include "TBall.h"
#include "TLine.h"
#include "TPinballTable.h"
#include "TTableLayer.h"


TFlipperEdge::TFlipperEdge(TCollisionComponent* collComp, char* activeFlag, unsigned int collisionGroup,
                           TPinballTable* table,
                           vector3* origin, vector3* vecT1, vector3* vecT2, float extendSpeed, float retractSpeed,
                           float collMult, float elasticity, float smoothness): TEdgeSegment(
	collComp, activeFlag, collisionGroup)
{
	vector3 crossProd{}, vecOriginT1{}, vecOriginT2{};

	Elasticity = elasticity;
	Smoothness = smoothness;
	CollisionMult = collMult;

	T1Src = static_cast<vector2>(*vecT1);
	T2Src = static_cast<vector2>(*vecT2);
	RotOrigin.X = origin->X;
	RotOrigin.Y = origin->Y;

	CirclebaseRadius = origin->Z + table->CollisionCompOffset;
	CirclebaseRadiusMSq = CirclebaseRadius * 1.01f * (CirclebaseRadius * 1.01f);
	CirclebaseRadiusSq = CirclebaseRadius * CirclebaseRadius;

	CircleT1Radius = vecT1->Z + table->CollisionCompOffset;
	CircleT1RadiusMSq = CircleT1Radius * 1.01f * (CircleT1Radius * 1.01f);
	CircleT1RadiusSq = CircleT1Radius * CircleT1Radius;

	vecOriginT1.X = vecT1->X - origin->X;
	vecOriginT1.Y = vecT1->Y - origin->Y;
	vecOriginT1.Z = 0.0;
	maths::normalize_2d(vecOriginT1);

	vecOriginT2.X = vecT2->X - origin->X;
	vecOriginT2.Y = vecT2->Y - origin->Y;
	vecOriginT2.Z = 0.0;
	maths::normalize_2d(vecOriginT2);

	AngleMax = acos(maths::DotProduct(vecOriginT1, vecOriginT2));
	maths::cross(vecOriginT1, vecOriginT2, crossProd);
	if (crossProd.Z < 0.0f)
		AngleMax = -AngleMax;

	FlipperFlag = MessageCode::TFlipperNull;
	AngleDst = 0.0;

	// 3DPB and FT have different formats for flipper speed:
	// 3DPB: Time it takes for flipper to go from source to destination, in sec.
	// FT: Flipper movement speed, in radians per sec.
	if (!pb::FullTiltMode)
	{
		auto angleMax = std::abs(AngleMax);
		retractSpeed = angleMax / retractSpeed;
		extendSpeed = angleMax / extendSpeed;
	}
	ExtendSpeed = extendSpeed;
	RetractSpeed = retractSpeed;

	const vector2 perpOriginT1Cc = {-vecOriginT1.Y, vecOriginT1.X};
	A2Src.X = perpOriginT1Cc.X * CirclebaseRadius + origin->X;
	A2Src.Y = perpOriginT1Cc.Y * CirclebaseRadius + origin->Y;
	A1Src.X = perpOriginT1Cc.X * CircleT1Radius + vecT1->X;
	A1Src.Y = perpOriginT1Cc.Y * CircleT1Radius + vecT1->Y;

	const vector2 perpOriginT1C = {vecOriginT1.Y, -vecOriginT1.X};
	B1Src.X = perpOriginT1C.X * CirclebaseRadius + origin->X;
	B1Src.Y = perpOriginT1C.Y * CirclebaseRadius + origin->Y;
	B2Src.X = perpOriginT1C.X * CircleT1Radius + vecT1->X;
	B2Src.Y = perpOriginT1C.Y * CircleT1Radius + vecT1->Y;

	if (AngleMax < 0.0f)
	{
		std::swap(A1Src, B1Src);
		std::swap(A2Src, B2Src);
	}

	auto dx = vecT1->X - RotOrigin.X;
	auto dy = vecT1->Y - RotOrigin.Y;
	auto distance1 = sqrt(dy * dy + dx * dx) + table->CollisionCompOffset + vecT1->Z;
	DistanceDiv = distance1;
	DistanceDivSq = distance1 * distance1;
	InvT1Radius = 1.0f / CircleT1Radius * 1.5f;

	if (AngleMax <= 0.0f)
	{
		ExtendSpeed = -ExtendSpeed;
	}
	else
	{
		RetractSpeed = -RetractSpeed;
	}
	set_control_points(CurrentAngle);
}

void TFlipperEdge::port_draw()
{
	set_control_points(CurrentAngle);
}

float TFlipperEdge::FindCollisionDistance(const ray_type& ray)
{
	ray_type dstRay{};
	if (ControlPointDirtyFlag)
		set_control_points(CurrentAngle);
	auto distance = maths::distance_to_flipper(this, ray, dstRay);
	if (distance >= 1e9f)
		return 1e9f;

	NextBallPosition = dstRay.Origin;
	CollisionDirection = dstRay.Direction;
	return distance;
}

// Flipper kick scale. Space Cadet's formula ignores the table's size, so on FT2 tables (10x the scale) flippers kicked at
// about a third of Space Cadet's flipper-to-plunger balance; 3x restores it. Options > Flipper Power adjusts on top.
float TFlipperEdge::PowerScale()
{
	float scale = pb::FT2FullScreen ? 3.0f : 1.0f;
	return scale * static_cast<float>(options::Options.FlipperPower.V) / 100.0f;
}

void TFlipperEdge::EdgeCollision(TBall* ball, float distance)
{
	ThrownBall = nullptr;
	if (FlipperFlag == MessageCode::TFlipperNull)
	{
		vpx_rules::FlipperHit(ball, maths::basic_collision(
			ball,
			&NextBallPosition,
			&CollisionDirection,
			Elasticity,
			Smoothness,
			1e9f,
			0));
		return;
	}

	vector2 t1NextPos{NextBallPosition.X - T1.X, NextBallPosition.Y - T1.Y},
	        t1RotOrigin{RotOrigin.X - T1.X, RotOrigin.Y - T1.Y};
	auto crossProduct = maths::cross(t1RotOrigin, t1NextPos);

	bool frontCollision = false;
	if (crossProduct <= 0)
	{
		if (AngleMax > 0)
			frontCollision = true;
	}
	else if (AngleMax <= 0)
	{
		frontCollision = true;
	}

	if (FlipperFlag == MessageCode::TFlipperRetract)
	{
		frontCollision ^= true;
		CollisionLinePerp = LineB.PerpendicularC;
	}
	else
	{
		CollisionLinePerp = LineA.PerpendicularC;
	}

	auto dx = NextBallPosition.X - RotOrigin.X;
	auto dy = NextBallPosition.Y - RotOrigin.Y;
	auto distanceSq = dy * dy + dx * dx;
	float hit;
	if (pb::VpxTable && frontCollision && FlipperFlag == MessageCode::TFlipperExtend)
	{
		// The formula below knows nothing of the flipper's length. On these tables it threw the ball slower than the
		// flipper moves: the flipper met it again, up to three times in one update, stood still each time, and the shot's
		// strength was a matter of luck. Here the ball leaves with the speed of the spot that hits it, CollisionMult
		// times, and what it brought along on top. Meeting it again changes nothing
		auto towards = maths::DotProduct(CollisionLinePerp, CollisionDirection);
		auto spot = std::fabs(MoveSpeed) * std::sqrt(distanceSq) * std::max(towards, 0.0f);
		ball->Position.X = NextBallPosition.X + CollisionDirection.X * 0.0005f;
		ball->Position.Y = NextBallPosition.Y + CollisionDirection.Y * 0.0005f;
		vector2 speed{ball->Direction.X * ball->Speed, ball->Direction.Y * ball->Speed};
		auto away = speed.X * CollisionDirection.X + speed.Y * CollisionDirection.Y;
		auto wanted = spot * CollisionMult * PowerScale() + std::max(-away, 0.0f) * Elasticity;
		if (ball == Gone && away > 0)
		{
			ThrownBall = ball;
			return;
		}
		if (!Rider && away > spot * -0.35f && distanceSq > circlebase.RadiusSq * 1.01f)
		{
			Rider = ball;
			RiderOut = maths::DotProduct(speed, Outwards());
			// Near the hinge a ball stays on for the whole stroke and goes to the flipper's own side; near the tip it is
			// thrown off early and goes across (APPROXIMATION: evenly in between)
			auto along = std::sqrt(distanceSq) / (DistanceDiv - CircleT1Radius);
			RiderLeaves = Clamp(1.25f - 1.1f * along, 0.1f, 1.0f);
			ball->CollisionComp = CollisionComponent; // the engine leaves it alone meanwhile
			ball->CollisionDisabledFlag = true;
		}
		else if (away < wanted)
		{
			ball->Direction.X = speed.X + CollisionDirection.X * (wanted - away);
			ball->Direction.Y = speed.Y + CollisionDirection.Y * (wanted - away);
			ball->Speed = maths::normalize_2d(ball->Direction);
		}
		ThrownBall = ball;
		vpx_rules::FlipperHit(ball, std::max(-away, 0.0f));
		return;
	}
	if (frontCollision)
	{
		float boost = 0;
		if (circlebase.RadiusSq * 1.01f < distanceSq)
		{
			auto v21 = std::fabs(MoveSpeed) * std::sqrt(distanceSq / DistanceDivSq);
			auto dot1 = maths::DotProduct(CollisionLinePerp, CollisionDirection);
			if (dot1 >= 0)
				boost = CollisionMult * dot1 * v21 * PowerScale();
		}

		auto threshold = boost <= 0.0f ? 1e9f : -1.0f;
		hit = maths::basic_collision(
			ball,
			&NextBallPosition,
			&CollisionDirection,
			Elasticity,
			Smoothness,
			threshold,
			boost);
	}
	else
	{
		auto elasticity = Elasticity;
		if (circlebase.RadiusSq * 1.01f < distanceSq)
			elasticity = (1.0f - std::sqrt(distanceSq / DistanceDivSq)) * Elasticity;
		hit = maths::basic_collision(ball, &NextBallPosition, &CollisionDirection, elasticity, Smoothness, 1e9f, 0.0);
	}
	vpx_rules::FlipperHit(ball, hit);
}

vector2 TFlipperEdge::Outwards() const
{
	// LineA runs from the tip to the hinge, or the other way on a flipper that turns the other way
	auto sign = AngleMax < 0 ? 1.0f : -1.0f;
	return {LineA.Direction.X * sign, LineA.Direction.Y * sign};
}

void TFlipperEdge::Ride(float seconds) // the flipper has just been turned, and the ball with it
{
	if (Rider->CollisionComp != CollisionComponent)
	{
		Rider = nullptr; // taken off the table meanwhile
		return;
	}
	if (ControlPointDirtyFlag)
		set_control_points(CurrentAngle);
	auto x = Rider->Position.X - RotOrigin.X, y = Rider->Position.Y - RotOrigin.Y;
	// flung outwards; a third of it, for the ball rolls and a real flipper takes its time to get going (APPROXIMATION)
	RiderOut += 0.3f * MoveSpeed * MoveSpeed * std::sqrt(x * x + y * y) * seconds;
	auto out = Outwards();
	Rider->Position.X += out.X * RiderOut * seconds;
	Rider->Position.Y += out.Y * RiderOut * seconds;
	x = Rider->Position.X - T1.X;
	y = Rider->Position.Y - T1.Y;
	if (x * out.X + y * out.Y > 0 || std::fabs(CurrentAngle) >= std::fabs(AngleMax) * RiderLeaves) // past the tip's middle, or far enough through the stroke
		LetGo();
}

void TFlipperEdge::LetGo()
{
	auto ball = Rider;
	Rider = nullptr;
	if (!ball || ball->CollisionComp != CollisionComponent)
		return;
	if (ControlPointDirtyFlag)
		set_control_points(CurrentAngle);
	auto x = ball->Position.X - RotOrigin.X, y = ball->Position.Y - RotOrigin.Y;
	auto up = std::fabs(MoveSpeed) * std::sqrt(x * x + y * y) * CollisionMult * PowerScale();
	auto normal = LineA.PerpendicularC;
	auto out = Outwards();
	ball->CollisionComp = nullptr;
	ball->Position.X += normal.X * 0.001f;
	ball->Position.Y += normal.Y * 0.001f;
	ball->Direction.X = normal.X * up + out.X * RiderOut;
	ball->Direction.Y = normal.Y * up + out.Y * RiderOut;
	ball->Speed = maths::normalize_2d(ball->Direction);
	ball->LastActiveTime = pb::time_ticks;
	Gone = ball;
}

void TFlipperEdge::place_in_grid(RectF* aabb)
{
	auto xMax = std::max(std::max(T2Src.X + CircleT1Radius, T1Src.X + CircleT1Radius), RotOrigin.X + CirclebaseRadius);
	auto yMax = std::max(std::max(T2Src.Y + CircleT1Radius, T1Src.Y + CircleT1Radius), RotOrigin.Y + CirclebaseRadius);
	auto xMin = std::min(std::min(T2Src.X - CircleT1Radius, T1Src.X - CircleT1Radius), RotOrigin.X - CirclebaseRadius);
	auto yMin = std::min(std::min(T2Src.Y - CircleT1Radius, T1Src.Y - CircleT1Radius), RotOrigin.Y - CirclebaseRadius);

	if (aabb)
	{
		aabb->Merge({xMax, yMax, xMin, yMin});
	}

	TTableLayer::edges_insert_square(yMin, xMin, yMax, xMax, this, nullptr);

	auto offset = 1.0f / InvT1Radius + pb::BallHalfRadius;
	XMin = xMin - offset;
	YMin = yMin - offset;
	XMax = xMax + offset;
	YMax = yMax + offset;
}

void TFlipperEdge::set_control_points(float angle)
{
	float sin, cos;
	maths::SinCos(angle, sin, cos);
	A1 = A1Src;
	A2 = A2Src;
	B1 = B1Src;
	B2 = B2Src;
	T1 = T1Src;
	maths::RotatePt(A1, sin, cos, RotOrigin);
	maths::RotatePt(A2, sin, cos, RotOrigin);
	maths::RotatePt(T1, sin, cos, RotOrigin);
	maths::RotatePt(B1, sin, cos, RotOrigin);
	maths::RotatePt(B2, sin, cos, RotOrigin);
	maths::line_init(LineA, A1.X, A1.Y, A2.X, A2.Y);
	maths::line_init(LineB, B1.X, B1.Y, B2.X, B2.Y);
	circlebase = {RotOrigin, CirclebaseRadiusSq};
	circleT1 = {T1, CircleT1RadiusSq};
	ControlPointDirtyFlag = false;
}

float TFlipperEdge::flipper_angle_delta(float timeDelta)
{
	if (FlipperFlag == MessageCode::TFlipperNull)
		return 0.0f;

	const auto deltaAngle = MoveSpeed * timeDelta;
	if (std::fabs(deltaAngle) > AngleRemainder)
		return AngleDst - CurrentAngle;
	return deltaAngle;
}

int TFlipperEdge::SetMotion(MessageCode code)
{
	Gone = nullptr;
	switch (code)
	{
	case MessageCode::TFlipperExtend:
		AngleRemainder = std::fabs(AngleMax - CurrentAngle);
		AngleDst = AngleMax;
		MoveSpeed = ExtendSpeed;
		break;
	case MessageCode::TFlipperRetract:
		AngleRemainder = std::fabs(CurrentAngle);
		AngleDst = 0.0f;
		MoveSpeed = RetractSpeed;
		break;
	case MessageCode::Reset:
		AngleRemainder = 0.0f;
		AngleDst = 0.0f;
		break;
	default: break;
	}

	if (AngleRemainder == 0.0f)
		code = MessageCode::TFlipperNull;

	FlipperFlag = code;
	return static_cast<int>(code);
}
