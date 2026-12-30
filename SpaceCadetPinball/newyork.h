#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// New York (Gottlieb 1976), a two-player add-a-ball electromechanical table. The table (pictures, walls, sounds) is
// converted from a Visual Pinball X table by vpx/build_newyork.py; these are its rules, translated from that
// table's script routine by routine. Used when the data file is that conversion (pb::NewYorkTable).
namespace newyork
{
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp); // a part's event
	int Recording(int soundIndex, TPinballComponent* source); // one of the recordings of a sound, at random
	void Nudged();
	bool TableHandler(MessageCode code);                   // the table's own messages
}
