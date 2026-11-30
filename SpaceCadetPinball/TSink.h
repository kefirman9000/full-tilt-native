#pragma once
#include "maths.h"
#include "TCollisionComponent.h"

class TSink :
	public TCollisionComponent
{
public:
	TSink(TPinballTable* table, int groupIndex);
	int Message(MessageCode code, float value) override;
	void Collision(TBall* ball, vector2* nextPosition, vector2* direction, float distance,
	               TEdgeSegment* edge) override;

	static void TimerExpired(int timerId, void* caller);

	float TimerTime;
	vector2 BallPosition{};
	vector3 BallThrowDirection{};
	float ThrowAngleMult;
	float ThrowSpeedMult1;
	float ThrowSpeedMult2;
	int SoundIndex4;
	int SoundIndex3;
	int PlayerMessagefieldBackup[4]{};
	// Full Tilt tables: the layer and height the sink puts its ball out on (FT1 15:8fdc reads them, 15:920d sets
	// them): attribute 1301's layer, else the sink's own collision group; the height is the ball radius plus 601[3]
	int EjectMask = 1;
	float EjectZ = 0.0f;
	void PlaceEjectedBall(TBall* ball) const;
	// FT2: the rules set the engine global 0x4464e8 before telling a sink to eject (67); the sink keeps it (+0xa5)
	// and the ball it puts out carries it (+0x140), e.g. 3 = thrown by one of Captain Hero's henchmen
	static int Ft2NextEjectTag;
	int EjectTag = 0;
	float MaxCatchSpeed = 1e9f; // FT2 attribute 401: a faster ball rolls over (mad.exe 0x41fc54)
};
