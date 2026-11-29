#pragma once

class TPinballTable;
class TTextBox;

// Full Tilt 2's message boxes (common\src\scoreman.cpp). A table's DAT lists them in the `boxes` group: player,
// ball count, score, jackpot, super jackpot, notify, skill shot, game over, extra ball, player 1-4 scores,
// multiplier, time in Captain Hero. Each record (one per resolution) is font group, x, y, width, height and the
// alignment (0 left, 1 centred, 2 right). The rules show a text in box N for some seconds (0x409d9c).
namespace ft2_boxes
{
	void Load(TPinballTable* table); // scoreman 0x409c48: read the boxes, make their text boxes
	void Clear();                    // 0x409d40
	// 0x409d9c: put `text` in box `index` at once (nullptr: empty it); seconds of 1e9 or more: until replaced
	void Show(int index, const char* text, float seconds);
	void ShowText(int index, int textId, float seconds); // 0x409ebc: the same with a text of the table's program
	// The text the side panel shows from the boxes: the latest timed one still up, else (game over) a standing one
	const char* PanelMessage(bool gameOver);
	int Count();
	TTextBox* Box(int index);
}
