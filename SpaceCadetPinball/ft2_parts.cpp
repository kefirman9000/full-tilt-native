#include "pch.h"
#include "ft2_parts.h"
#include "TTableLayer.h"
#include <algorithm>
#include "timer.h"
#include "maths.h"

#include "loader.h"
#include "control.h"
#include "pb.h"
#include "TBall.h"
#include "TLine.h"
#include "TPinballTable.h"

TFT2RampExit::TFT2RampExit(TPinballTable* table, int groupIndex) : TCollisionComponent(table, groupIndex, false)
{
	auto arr = loader::query_float_attribute(groupIndex, 0, 1301);
	if (!arr)
		return;
	if (!pb::FT2FullScreen)
	{
		Ft1 = true;
		Layer0 = 1 << static_cast<int>(floor(arr[0]));
		Layer1 = 1 << static_cast<int>(floor(arr[1]));
		BallOffset = arr[7];
		vector2 a{arr[3], arr[4]}, b{arr[5], arr[6]};
		Line0 = new TLine(this, &ActiveFlag, Layer0, a, b);
		Line0->place_in_grid(&AABB);
		EdgeList.push_back(Line0);
		auto line1 = new TLine(this, &ActiveFlag, Layer1, b, a);
		line1->place_in_grid(&AABB);
		EdgeList.push_back(line1);
		return;
	}
	TargetGroup = 1 << static_cast<int>(floor(arr[0]));
	BallOffset = arr[7];
	vector2 a{arr[3], arr[4]}, b{arr[5], arr[6]};
	// 1301 = target layer, source layer, point count, two points, ball offset (as Space Cadet's ramp exits).
	// The line only exists on the source layer, from either side. Putting it on every layer also caught balls
	// rolling on the main playfield and moved them to a ramp layer with no floor, so they fell off the table.
	auto source = static_cast<int>(floor(arr[1]));
	int layers = 1 << source;
	if (source == static_cast<int>(floor(arr[0])) || source < 0 || source > 15)
		layers = 0xFFFE & ~TargetGroup;
	for (auto pts : {std::make_pair(a, b), std::make_pair(b, a)})
	{
		auto line = new TLine(this, &ActiveFlag, layers, pts.first, pts.second);
		line->place_in_grid(&AABB);
		EdgeList.push_back(line);
	}
}

// A ball that changes layer at an exit line may already be just behind a wall of its new layer that starts before
// the line (Skulduggery's habitrail behind a_blocf: its funnel's side walls lie across the exit line). Walls only
// stop balls from their front, so a fast ball went on through and off the table. Put it back in front, bouncing.
void TFT2RampExit::push_out_of_walls(TBall* ball)
{
	auto table = PinballTable;
	auto& p = ball->Position;
	for (auto part : table->ComponentList)
	{
		auto comp = dynamic_cast<TCollisionComponent*>(part);
		if (!comp || comp == this)
			continue;
		for (auto edge : comp->EdgeList)
		{
			auto line = dynamic_cast<TLine*>(edge);
			if (!line || !(line->CollisionGroup & ball->CollisionMask) || !line->ActiveFlagPtr || !*line->ActiveFlagPtr)
				continue;
			auto& l = line->Line;
			vector2 n{l.Direction.Y, -l.Direction.X}; // the side rays hit it from (maths::ray_intersect_line)
			auto s = (p.X - l.Origin.X) * n.X + (p.Y - l.Origin.Y) * n.Y;
			if (s >= 0.0f || s < -ball->Radius * 2.0f)
				continue;
			auto along = l.Direction.X != 0.0f ? p.X - s * n.X : p.Y - s * n.Y; // the foot on the line
			if (along < l.MinCoord || along > l.MaxCoord)
				continue;
			p.X += n.X * (0.01f - s);
			p.Y += n.Y * (0.01f - s);
			auto into = ball->Direction.X * n.X + ball->Direction.Y * n.Y;
			if (into < 0.0f)
			{
				ball->Direction.X -= 2.0f * into * n.X;
				ball->Direction.Y -= 2.0f * into * n.Y;
			}
		}
	}
}

void TFT2RampExit::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge)
{
	// Pass through and continue on the target layer (as Space Cadet's ramps do with their exit lines)
	ball->not_again(edge);
	ball->Position.X = nextPosition->X;
	ball->Position.Y = nextPosition->Y;
	ball->RayMaxDistance -= distance;
	ball->CollisionFlag = 0;
	if (Ft1)
	{
		bool first = edge == Line0;
		ball->CollisionMask = first ? Layer1 : Layer0; // the height stays as it is (16:0650 sets only the layer)
		// End this step here: the rest of it was found against the old layer's walls
		ball->RayMaxDistance = 0.0f;
		push_out_of_walls(ball);
		control::handler(first ? MessageCode::Ft1RampExit3 : MessageCode::Ft1RampExit2, this);
		return;
	}
	ball->CollisionMask = TargetGroup;
	ball->Position.Z = ball->Radius + BallOffset;
}

TFT2Diverter::TFT2Diverter(TPinballTable* table, int groupIndex) : TCollisionComponent(table, groupIndex, false)
{
	// 16:0d6e: the lines come from the visual's two points or from attribute 604's records [2, x1, y1, x2, y2, -]
	// (ended by another number); each record is a one-way pair (16:0b30). ActiveFlag starts 1 (collision base)
	visualStruct visual{};
	loader::query_visual(groupIndex, 0, &visual);
	auto time = loader::query_float_attribute(groupIndex, 0, 407);
	FlashTime = time ? time[0] : 0.1f;
	if (visual.FloatArrCount == 2)
	{
		AddLines({visual.FloatArr[0], visual.FloatArr[1]}, {visual.FloatArr[2], visual.FloatArr[3]},
		         visual.CollisionGroup);
		return;
	}
	auto arr = loader::query_float_attribute(groupIndex, 0, 604);
	for (; arr && arr[0] == 2.0f; arr += 6)
		AddLines({arr[1], arr[2]}, {arr[3], arr[4]}, visual.CollisionGroup);
}

void TFT2Diverter::AddLines(vector2 p1, vector2 p2, int collisionGroup)
{
	// 16:0b30: p1 -> p2 a wall (WallValue 0), offset by the table's collision offset; p2 -> p1 the open way
	// (WallValue 1), offset by -0.8 of it, as TOneway
	auto line = new TLine(this, &ActiveFlag, collisionGroup, p1, p2);
	line->Offset(PinballTable->CollisionCompOffset);
	line->place_in_grid(&AABB);
	EdgeList.push_back(line);
	line = new TLine(this, &ActiveFlag, collisionGroup, p2, p1);
	line->Offset(-PinballTable->CollisionCompOffset * 0.8f);
	line->place_in_grid(&AABB);
	EdgeList.push_back(line);
	OpenWay.push_back(line);
}

void TFT2Diverter::SetOn(bool on)
{
	// 16:129f / 16:127e. The sounds the original plays here (+0x68 / +0x6a) are not set by its constructor, so none
	ActiveFlag = on ? 1 : 0;
	SpriteSet(on ? 0 : -1);
}

int TFT2Diverter::Message(MessageCode code, float value)
{
	// 16:11b2
	switch (code)
	{
	case MessageCode::TBlockerDisable: // FT1 55
	case MessageCode::TGateDisable:    // FT1 62
	case MessageCode::Ft1Deactivate:   // FT1 76
		SetOn(false);
		break;
	case MessageCode::TBlockerEnable: // FT1 56
	case MessageCode::TGateEnable:    // FT1 63
	case MessageCode::Ft1Activate:    // FT1 75
		SetOn(true);
		break;
	case MessageCode::PlayerChanged: // FT1 1022: on / off kept per player
	{
		auto current = PinballTable->CurrentPlayer;
		auto next = static_cast<int>(floor(value));
		if (current >= 0 && current < 4)
			PlayerActive[current] = ActiveFlag;
		if (next >= 0 && next < 4)
			SetOn(PlayerActive[next] != 0);
		break;
	}
	case MessageCode::Reset: // FT1 1026: off for every player
		for (auto& active : PlayerActive)
			active = 0;
		SetOn(false);
		break;
	default:
		break;
	}
	return 0;
}

void TFT2Diverter::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance,
                             TEdgeSegment* edge)
{
	// 16:0f35
	if (std::find(OpenWay.begin(), OpenWay.end(), edge) == OpenWay.end())
	{
		if (PinballTable->TiltLockFlag)
			maths::basic_collision(ball, nextPosition, direction, Elasticity, Smoothness, 1000000000.0f, 0.0f);
		else if (maths::basic_collision(ball, nextPosition, direction, Elasticity, Smoothness, Threshold, Boost) >
			0.2f && SoftHitSoundId)
			loader::play_sound(SoftHitSoundId, ball, "TFT2Diverter1");
		return;
	}
	ball->not_again(edge);
	ball->Position.X = nextPosition->X;
	ball->Position.Y = nextPosition->Y;
	ball->RayMaxDistance -= distance;
	if (!PinballTable->TiltLockFlag)
	{
		if (HardHitSoundId)
			loader::play_sound(HardHitSoundId, ball, "TFT2Diverter2");
		control::handler(MessageCode::ControlCollision, this); // FT1 74
	}
	SpriteSet(ListBitmap && ListBitmap->size() > 1 ? 1 : -1);
	// The original starts a new timer on every pass without keeping it; here the one before is replaced
	if (Timer)
		timer::kill(Timer);
	Timer = timer::set(FlashTime, this, FlashOver);
}

void TFT2Diverter::FlashOver(int timerId, void* caller)
{
	// 16:0eb1: the picture as the diverter stands
	auto diverter = static_cast<TFT2Diverter*>(caller);
	diverter->Timer = 0;
	diverter->SpriteSet(diverter->ActiveFlag ? 0 : -1);
}

TFt1Accelerator::TFt1Accelerator(TPinballTable* table, int groupIndex) : TCollisionComponent(table, groupIndex, true)
{
	// 16:07bf: the collision base builds the walls of attribute 600; the throw comes from the visual's kicker
	visualStruct visual{};
	loader::query_visual(groupIndex, 0, &visual);
	ThrowDirection = visual.Kicker.ThrowBallDirection;
	ThrowAngleMult = visual.Kicker.ThrowBallAngleMult;
	ThrowSpeedMult1 = visual.Kicker.Boost;
	ThrowSpeedMult2 = visual.Kicker.ThrowBallMult / 100.0f;
	SoundIndex = visual.SoundIndex3;
	// The field: a circle at the middle of the walls' box, radius the box's larger side / 1.8 (5:1442)
	auto radius = std::max(AABB.XMax - AABB.XMin, AABB.YMax - AABB.YMin) / 1.8f;
	circle_type circle{};
	circle.RadiusSq = radius * radius;
	circle.Center.X = (AABB.XMin + AABB.XMax) / 2.0f;
	circle.Center.Y = (AABB.YMin + AABB.YMax) / 2.0f;
	Field.ActiveFlag = &ActiveFlag;
	Field.CollisionComp = this;
	Field.CollisionGroup = visual.CollisionGroup;
	TTableLayer::edges_insert_circle(&circle, nullptr, &Field);
}

void TFt1Accelerator::Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance,
                                TEdgeSegment* edge)
{
	// 16:0951: every wall lets the ball through; unless tilted the ball is kept for the field, stops colliding for
	// this frame, the sound plays and the rules hear it (FT1 74)
	ball->not_again(edge);
	ball->Position.X = nextPosition->X;
	ball->Position.Y = nextPosition->Y;
	ball->RayMaxDistance -= distance;
	if (PinballTable->TiltLockFlag)
		return;
	Ball = ball;
	ball->CollisionDisabledFlag = true;
	loader::play_sound(SoundIndex, ball, "TFt1Accelerator");
	control::handler(MessageCode::ControlCollision, this);
}

int TFt1Accelerator::FieldEffect(TBall* ball, vector2* vecDst)
{
	// 16:0a9a: the kept ball is thrown once (3:076b, TBall::throw_ball); the field itself adds no force
	if (Ball == ball)
	{
		Ball = nullptr;
		ball->throw_ball(&ThrowDirection, ThrowAngleMult, ThrowSpeedMult1, ThrowSpeedMult2);
	}
	return 0;
}
