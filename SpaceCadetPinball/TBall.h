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
	static std::vector<std::string> AvailableStyles();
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
