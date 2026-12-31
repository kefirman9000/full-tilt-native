#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// Any table converted from Visual Pinball whose rules are in the machine's ROM (machine.h says which boards there are). Nothing
// about a table is in here: a wiring file next to its data file (same name, .WIR; written by vpx/convert.py) says which
// switch, coil and lamp is what and where a ball goes off the playfield. The file's lines are explained in
// vpx/WIRING.md. The Addams Family has its own older version of this (addams.cpp).
namespace romtable
{
	bool Exists(); // is there a wiring file for the table that is being loaded
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp);
	bool TableHandler(MessageCode code);
	void Nudged();
	float Loudness(int soundIndex, TPinballComponent* source);
	void Frame(float seconds);
	bool Input(MessageCode code);
}
