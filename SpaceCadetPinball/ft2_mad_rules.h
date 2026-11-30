#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// Mad Scientist's rules, translated one to one from mad.exe (mad\src\control.cpp, 0x42c500-0x433250, 180
// functions; rule table 0x444004, 53 entries; tag list 0x444354, 266 entries; light sequences set up by 0x4332d4).
// Conventions as ft2_hero.h.
//
// These rules run Mad Scientist; FT2_MAD_OLD=1 brings back the earlier re-created rules (ft2_mad.cpp).
namespace ft2_mad_rules
{
	bool Wanted();
	bool WantedHere(); // Wanted() and the table loading is MAD.DAT
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp);
	bool TableHandler(MessageCode code);
	void Event(int event);
	void CheatKey(int key);
}
