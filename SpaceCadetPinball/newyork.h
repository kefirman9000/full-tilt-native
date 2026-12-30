#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// New York (Gottlieb 1976), a two-player add-a-ball electromechanical table. The table (pictures, walls, sounds) is
// converted from a Visual Pinball X table by vpx/build_newyork.py; these are its rules, translated from that
// table's script routine by routine. Found by the data file's name (vpx_rules.cpp).
namespace newyork
{
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp); // a part's event
	int Recording(int soundIndex, TPinballComponent* source); // wall hits: by the ball's speed
	float Loudness(int soundIndex, TPinballComponent* source); // rubbers and walls: by the ball's speed
	void Nudged();
	bool TableHandler(MessageCode code);                   // the table's own messages
}
