#pragma once

#include <cstdint>
#include <vector>

class TBall;
struct gdrv_bitmap8;
class TFlipper;
class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// Tables converted from Visual Pinball X by vpx/ (pb::VpxTable). Each has its rules, translated from the table's
// script, in a file of its own; newyork.cpp is the worked example, vpx/PORTING.md the guide. To add a table: write
// its file and add one line to the list in vpx_rules.cpp. Without rules a converted table runs on ft2_control's
// generic ones, which is enough to try its pictures, walls and parts.
namespace vpx_rules
{
	struct Rules
	{
		const char* Table;                                           // the name in the data file
		bool (*Link)(TPinballTable* table);                          // the table is loaded
		void (*Clear)();                                             // it is being unloaded
		bool (*Handle)(MessageCode code, TPinballComponent* cmp);    // a part's event; true: dealt with
		bool (*TableHandler)(MessageCode code);                      // the table's own messages; true: dealt with
		void (*Nudged)();                                            // each nudge; the rules count the tilt. May be null
		int (*Recording)(int soundIndex, TPinballComponent* source); // chooses a recording itself, or -1. May be null
		float (*Loudness)(int soundIndex, TPinballComponent* source); // 0..1, by the ball's speed. May be null
		// For a machine whose own program runs the table (wpc.h); all null / false for the others
		void (*Frame)(float seconds);                                // every update of the engine
		bool (*Input)(MessageCode code);                             // flipper buttons; true: dealt with
		bool OwnBalls;                                               // the rules serve the balls, not the engine
	};

	// How fast a flipper goes up (radians a second) and how much faster than itself it throws a ball, whatever the data
	// file says (so tables converted before get it too). Every converted table starts with 30 and 1.1 (by feel)
	void SetFlipper(TFlipper* flipper, float speed, float throws);
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp);
	bool TableHandler(MessageCode code);
	bool Input(MessageCode code);
	bool OwnBalls();
	bool CountsTilt(); // the rules count the nudges, in place of the engine's timing
	void Nudged();
	// One of a sound's recordings (snd_NAME, snd_NAME_2, snd_NAME_3 ...) at random, as Visual Pinball scripts pick them
	int Recording(int soundIndex, TPinballComponent* source);
	const std::vector<int>* Recordings(int soundIndex);
	float Loudness(int soundIndex, TPinballComponent* source);
	// The two sounds the engine has no place for, as most scripts play them (Fleep's sound package): snd_roll, the ball
	// rolling, and snd_fliphit, the ball against a flipper's rubber. Tables without these sounds stay silent there
	void Frame(float seconds);
	void FlipperHit(TBall* ball, float speed);
	// A machine's dot matrix display, 128 x 32 dots of 0..3, into its picture
	void PaintDots(gdrv_bitmap8* bmp, const uint8_t* dots);
	constexpr float VpSpeed = 0.012f * 100.0f; // the engine's speed for one Visual Pinball unit per 10 ms
}
