#pragma once

class TPinballTable;
class TPinballComponent;
enum class MessageCode;

// Captain Hero's rules, translated one to one from hero.exe (hero\src\control.cpp, 0x40107c-0x40943c, 245
// functions). The rule table at 0x4403a0 links 133 parts to their rule functions; the parts' messages come in
// Full Tilt 2 numbering (below 1000 the Full Tilt 1 code + 2; lights keep this engine's numbers): see
// ft2/ft1_engine.md. Engine services the rules use: ft2_boxes (scoreman boxes), ft2_floaters (EmitText),
// the table's AddScore (pbctrl.cpp 0x42a100).
//
// These rules run Captain Hero; FT2_HERO_OLD=1 brings back the earlier re-created rules (ft2_control.cpp).
namespace ft2_hero
{
	bool Wanted();
	bool Link(TPinballTable* table);
	void Clear();
	bool Handle(MessageCode code, TPinballComponent* cmp); // a part's message to the rules
	bool TableHandler(MessageCode code);                    // the table's own messages (0x407320)
	void Event(int event);                                  // the engine's notices 0x5f (tilt warning), 0x60 (tilt): 0x408c20
	void CheatKey(int key);                                 // '0'-'6' with cheats on: 0x408ccc
}
