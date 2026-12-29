#pragma once
#include "TCollisionComponent.h"
#include "TEdgeManager.h"
#include "maths.h"

class TLine;

// Full Tilt 1 parts the Space Cadet decomp never had (Skulduggery, Dragon's Keep):
//  type 1035: ramp exit line - a ball crossing it drops from a ramp layer to another layer (attribute 1301:
//             target layer, enabled, 2 points, ball height offset)
//  type 1043: diverter (Full Tilt 1 16:0d6e) - a one-way wall the table rules switch on and off (attribute 604:
//             line records); a ball crossing it the open way tells the rules (ControlCollision) and lights its
//             second picture for attribute 407 seconds (0.1 by default)
//  type 1036: accelerator (Full Tilt 1 16:07bf) - walls (attribute 600) the ball passes through; the ball that
//             crossed is thrown along the visual's kicker direction by its field (a circle over its box)
class TFT2RampExit : public TCollisionComponent
{
public:
	TFT2RampExit(TPinballTable* table, int groupIndex);
	void Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge) override;

private:
	int TargetGroup = 1;
	float BallOffset = 0;
	// Full Tilt 1 (16:02fa / 16:0650): two lines, one per layer. A ball on layer 1301[0] crossing the first moves to
	// layer 1301[1] (the rules hear 86), one on 1301[1] crossing the second moves to 1301[0] (85)
	bool Ft1 = false;
	int Layer0 = 1, Layer1 = 1;
	TLine* Line0 = nullptr;
	void push_out_of_walls(TBall* ball);
};

class TFT2Diverter : public TCollisionComponent
{
public:
	TFT2Diverter(TPinballTable* table, int groupIndex);
	int Message(MessageCode code, float value) override;
	void Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge) override;

private:
	void AddLines(vector2 p1, vector2 p2, int collisionGroup);
	void SetOn(bool on);
	static void FlashOver(int timerId, void* caller);
	float FlashTime = 0.1f;       // +0x70
	char PlayerActive[4]{};       // +0x74: ActiveFlag per player
	std::vector<TEdgeSegment*> OpenWay; // the lines with WallValue 1 (16:0b30's second line): the ball passes
	int Timer = 0;
};

class TFt1Accelerator : public TCollisionComponent
{
public:
	TFt1Accelerator(TPinballTable* table, int groupIndex);
	void Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance, TEdgeSegment* edge) override;
	int FieldEffect(TBall* ball, vector2* vecDst) override;

private:
	TBall* Ball = nullptr;          // +0x68: the ball that crossed
	vector3 ThrowDirection{};       // +0x6c
	float ThrowAngleMult = 0;       // +0x78
	float ThrowSpeedMult1 = 0;      // +0x7c
	float ThrowSpeedMult2 = 0;      // +0x80
	int SoundIndex = 0;             // +0x84
	field_effect_type Field{};      // +0x86
};
