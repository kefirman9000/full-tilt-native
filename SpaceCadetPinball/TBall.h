#pragma once
#include "maths.h"
#include "TCollisionComponent.h"
#include "TEdgeSegment.h"

class TBall : public TCollisionComponent, public TEdgeSegment
{
public :
	TBall(TPinballTable* table, int groupIndex);
	// Ball look: "" = standard, else a ball set in the table data ("<style>_ball<res>", e.g. Hero/Mad's slime ball)
	void SetStyle(const std::string& style);
	void UseSecondBitmap();
	static std::vector<std::string> AvailableStyles();
	// Full Tilt 1 engine flag ds:0x1d0: which bitmap of each ball frame a new ball takes (0 the ball, 1 the second
	// one, the smiley). The ball constructor (3:05af) copies it to the loader's bitmap index (ds:0x9c0, read by
	// 11:0d47) and clears it when a frame has no second bitmap. Only Dragon's Keep's PB and Skulduggery's GMAX
	// cheats change it (1 - flag); it starts at 0 and is never reset
	static int SecondBitmap;
	void Repaint();
	void not_again(TEdgeSegment* edge);
	bool already_hit(const TEdgeSegment& edge) const;
	int Message(MessageCode code, float value) override;
	vector2 get_coordinates() override;
	void Disable();
	void throw_ball(vector3* direction, float angleMult, float speedMult1, float speedMult2);
	void place_in_grid(RectF* aabb) override {}
	void EdgeCollision(TBall* ball, float distance) override;
	float FindCollisionDistance(const ray_type& ray) override;

	vector3 Position{};
	vector3 PrevPosition{};
	// Position at the start of the latest physics update, used to blend the ball sprite between updates.
	vector3 RenderPrevPosition{};
	bool RenderPrevValid{};
	vector3 Direction{};
	float Speed;
	float RayMaxDistance;
	float TimeDelta;
	vector2 RampFieldForce{};
	TCollisionComponent* CollisionComp;
	int CollisionMask;
	int Ft2Tag = 0; // FT2 ball +0x140: who put the ball out (see TSink::Ft2NextEjectTag)
	TEdgeSegment* Collisions[16]{};
	int EdgeCollisionCount;
	bool EdgeCollisionResetFlag{};
	vector3 CollisionOffset{};
	int CollisionFlag;
	float Radius;
	bool HasGroupFlag;
	int StuckCounter = 0;
	int LastActiveTime{};
	float VisualZArray[50]{};
	bool CollisionDisabledFlag{};
};
