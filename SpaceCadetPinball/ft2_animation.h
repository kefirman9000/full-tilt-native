#pragma once
#include "TPinballComponent.h"
#include <string>
#include <vector>

struct gdrv_bitmap8;

// Full Tilt animations the Space Cadet decomp never had:
//  type 1044: one object with several frames (Alien Daze's sockets and beam-outs)
//  type 1045: one object per frame, frames share a name (Mad Scientist's bubbling_01..25, flask_mixing_01..16...)
// Drawn like the ball: a picture at a screen position with a depth, so ramps and toys in front still cover it.
// Only animations flagged to run on their own (attribute 905, e.g. Mad's bubbling plunger tube) play for now;
// the rest are started by table rules that don't exist yet.
class TFT2Animation : public TPinballComponent
{
public:
	TFT2Animation(TPinballTable* table, int groupIndex);
	~TFT2Animation() override;
	// Type 1045: add this group as the next frame of the animation it belongs to (created on its first frame)
	static void AddFrameObject(TPinballTable* table, int groupIndex);
	int Message(MessageCode code, float value) override;
	// Full Tilt 2's own animation messages (hero.exe 0x40b5b4), FT2 numbering:
	//  113 first frame, 114 last frame, 115 run to the first (value bit 0) or last frame, looping when bit 1 is set,
	//  116 run to frame `value`, 117 show frame `value` (below 0 hides it), 118 next frame, 119 set the rest frame,
	//  1026 table reset: stop and show the rest frame
	int Ft2Message(int code, float value);
	// The rules hear 63 (FT2 "arrived") when a run that does not loop reaches its frame (0x40b4cc)
	static void (*Ft2Arrived)(TFT2Animation* animation);
	int CurrentFrame() const { return Frame; }
	void Start();
	void Stop();
	// Mad Scientist's plunger tube bubbles while the plunger is pulled back, not all the time
	bool PlungerLinked = false;

private:
	void AddFrames(int groupIndex);
	void ShowFrame();
	static void Tick(int timerId, void* caller);
	static void Ft2Step(int timerId, void* caller);
	void ShowFt2Frame(int frame);

	int Frame = -1;      // +0x30
	int Target = 0;      // +0x2f
	int Rest = -1;       // +0x2e (attribute 409)
	bool Loop = false;   // +0x2d bit 0
	int Ft2Timer = 0;    // +0x31

	std::vector<gdrv_bitmap8*> Frames;
	std::string BaseName;
	int X = 0, Y = 0;
	uint16_t Depth = 0;
	float FrameTime = 0.1f; // attribute 903 (+0x35)
	size_t Current = 0;
	int Timer = 0;
	bool Running = false;
	bool AutoStart = false;
};
