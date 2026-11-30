#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// Alien Daze's rules, translated one to one from Alien.exe (alien\src\control.cpp, 0x42c418-0x432a6c, 127
// functions; rule table 0x442dd8, 63 entries; tag list 0x4431c8, 221 entries). Conventions as ft2_hero.h: messages
// in Full Tilt 2 numbers, each function under its original address.
//
// These rules run Alien Daze; FT2_ALIEN_OLD=1 brings back the earlier re-created rules (ft2_alien.cpp).
namespace ft2_alien_rules
{
	bool Wanted();
	bool WantedHere(); // Wanted() and the table loading is ALIEN.DAT
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp);
	bool TableHandler(MessageCode code);
	void Event(int event);
}
