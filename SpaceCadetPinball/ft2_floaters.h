#pragma once

class TPinballTable;
class TPinballComponent;

// Full Tilt 2's floating texts (common\src\scoreman.cpp EmitText, floater.cpp, fontman.cpp): a text that pops up
// over a part of the table for some seconds, centred on the part's picture plus the part's own offset (attribute
// 1900 + resolution) and the caller's. Style 0 and 1 use the table's first font, style 2 the second (the `fonts`
// group: floater_font_a, floater_font_c in Captain Hero).
namespace ft2_floaters
{
	void Load(TPinballTable* table);
	void Clear();
	// 0x40a010 EmitText(style, part, text, dx, dy, seconds); part nullptr: the middle of the screen. Returns the
	// floater (0: none); seconds of 1e9 or more: up until released
	int EmitText(int style, TPinballComponent* part, const char* text, int dx, int dy, float seconds);
	// 0x40a2b0 / 0x40a2fc / 0x40a348: the same with a text of the table's program (style 0 / 1 / 2)
	int EmitTextId(int style, TPinballComponent* part, int textId, int dx, int dy, float seconds);
	// 0x40c218 through the rules' 0x4011a0: take a floater down now (if it is still up) and zero the handle
	void Release(int& floater);
	// 0x40a374 EmitScore(part, points): the points, style 2, a random offset, 0.4 s
	void EmitScore(TPinballComponent* part, int points);
}
