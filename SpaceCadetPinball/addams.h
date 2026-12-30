#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// The Addams Family (Bally 1992). Its rules are not translated: the machine's own program runs, from the ROM files next
// to the table, on an emulated CPU and sound board (wpc.h, wpc_sound.h). This file is the playfield between that
// program and the engine: switches, coils, lamps, display, motors, magnets, and the ways a ball takes off the
// playfield (ramps, subway, locks). Which switch and coil is what comes from the Visual Pinball table's script.
namespace addams
{
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp);
	bool TableHandler(MessageCode code);
	void Nudged();
	float Loudness(int soundIndex, TPinballComponent* source);
	void Frame(float seconds);
	bool Input(MessageCode code);
}
