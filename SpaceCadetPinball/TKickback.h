#pragma once
#include "TCollisionComponent.h"

class TKickback :
	public TCollisionComponent
{
public:
	TKickback(TPinballTable* table, int groupIndex);
	int Message(MessageCode code, float value) override;
	void Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance,
		TEdgeSegment* edge) override;

	static void TimerExpired(int timerId, void* caller);

	float TimerTime;
	float TimerTime2;
	int Timer;
	int KickActiveFlag;
	// Full Tilt 1 (15:4f92 - 15:5400): +0x76, set by 76: the kickback is hit but never arms
	int Ft1Disarmed = 0;
	static void Ft1Armed(int timerId, void* caller);
	static void Ft1Done(int timerId, void* caller);
};
