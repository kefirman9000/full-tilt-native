#pragma once
#include "gdrv.h"

#include <string>

struct scoreStruct
{
	int Score;
	bool DirtyFlag;
	gdrv_bitmap8* BackgroundBmp;
	int OffsetX;
	int OffsetY;
	int Width;
	int Height;
	gdrv_bitmap8* CharBmp[10];
};

struct score_msg_font_type
{
	int GapWidth;
	int Height;
	gdrv_bitmap8* Chars[128]{};
};


class score
{
public:
	static score_msg_font_type* msg_fontp;
	static score_msg_font_type* picture_fontp; // Full Tilt 1 tables: font2, pictures from character 32
	static int init();
	static scoreStruct* create(LPCSTR fieldName, gdrv_bitmap8* renderBgBmp);
	static scoreStruct* dup(scoreStruct* score, int scoreIndex);
	static void load_msg_font(LPCSTR lpName);
	static score_msg_font_type* load_font(LPCSTR lpName);
	// A font from its first group (' '; the glyphs follow, one group each): Full Tilt 2's box fonts
	static score_msg_font_type* load_font_group(int groupIndex);
	static void unload_msg_font();
	static void erase(scoreStruct* score, int blitFlag);
	static void set(scoreStruct* score, int value);
	static void update(scoreStruct* score);
	static void string_format(int score, char* str);
	// Converted tables with a machine's display: the scores in the mission box
	static void show_board(int player, bool playing);
};
