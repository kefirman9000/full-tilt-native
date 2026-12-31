#include "pch.h"
#include "score.h"
#include "TTextBox.h"
#include "TPinballTable.h"
#include "high_score.h"

#include "EmbeddedData.h"
#include "fullscrn.h"
#include "loader.h"
#include "GroupData.h"
#include "pb.h"
#include "render.h"


score_msg_font_type* score::msg_fontp;
score_msg_font_type* score::picture_fontp;

int score::init()
{
	return 1;
}

scoreStruct* score::create(LPCSTR fieldName, gdrv_bitmap8* renderBgBmp)
{
	auto score = new scoreStruct();
	if (!score)
		return nullptr;
	score->Score = -9999;
	score->BackgroundBmp = renderBgBmp;

	// Experimental: FT2 tables name these records differently (score_box, ballcount_box, player_box)
	if (pb::FT2FullScreen)
	{
		if (!strcmp(fieldName, "score1")) fieldName = "score_box";
		else if (!strcmp(fieldName, "ballcount1")) fieldName = "ballcount_box";
		else if (!strcmp(fieldName, "player_number1")) fieldName = "player_box";
	}

	/*Full tilt: score box dimensions index is offset by resolution*/
	auto dimensionsId = pb::record_table->record_labeled(fieldName) + fullscrn::GetResolution();
	auto dimensions = reinterpret_cast<int16_t*>(loader::loader_table->field(dimensionsId,
	                                                                         FieldTypes::ShortArray));
	if (!dimensions)
	{
		delete score;
		return nullptr;
	}
	int groupIndex = *dimensions++;
	// FT2 fonts are ASCII tables starting at ' ', so digit 0 is 16 glyphs in
	if (pb::FT2FullScreen)
		groupIndex += '0' - ' ';
	score->OffsetX = *dimensions++;
	score->OffsetY = *dimensions++;
	score->Width = *dimensions++;
	score->Height = *dimensions;

	for (int index = 0; index < 10; index++)
	{
		score->CharBmp[index] = loader::loader_table->GetBitmap(groupIndex);
		++groupIndex;
	}
	return score;
}

scoreStruct* score::dup(scoreStruct* score, int scoreIndex)
{
	return new scoreStruct(*score);
}

void score::load_msg_font(LPCSTR lpName)
{
	msg_fontp = load_font(lpName);
}

score_msg_font_type* score::load_font(LPCSTR lpName)
{
	if (!pb::record_table)
		return nullptr;

	int groupIndex = pb::record_table->record_labeled(lpName);
	if (groupIndex < 0)
		return nullptr;
	return load_font_group(groupIndex);
}

score_msg_font_type* score::load_font_group(int groupIndex)
{
	if (!pb::record_table || groupIndex < 0)
		return nullptr;

	auto msg_fontp = new score_msg_font_type();

	// FT font has multiple resolutions
	auto gapArray = reinterpret_cast<int16_t*>(pb::record_table->field(groupIndex, FieldTypes::ShortArray));
	if (gapArray)
		msg_fontp->GapWidth = gapArray[fullscrn::GetResolution()];
	else
		msg_fontp->GapWidth = 0;

	for (auto charIndex = 32; charIndex < 128; charIndex++, ++groupIndex)
	{
		auto bmp = pb::record_table->GetBitmap(groupIndex);
		if (!bmp)
			break;
		if (!msg_fontp->Height)
			msg_fontp->Height = bmp->Height;
		msg_fontp->Chars[charIndex] = bmp;
	}
	return msg_fontp;
}


void score::unload_msg_font()
{
	delete picture_fontp;
	picture_fontp = nullptr;
	if (msg_fontp)
	{
		delete msg_fontp;
		msg_fontp = nullptr;
	}
}

void score::erase(scoreStruct* score, int blitFlag)
{
	if (score)
	{
		if (score->BackgroundBmp)
			gdrv::copy_bitmap(
				render::vscreen,
				score->Width,
				score->Height,
				score->OffsetX,
				score->OffsetY,
				score->BackgroundBmp,
				score->OffsetX,
				score->OffsetY);
		else if (pb::FT2FullScreen)
			render::restore_area(score->OffsetX, score->OffsetY, score->Width, score->Height);
		else
			gdrv::fill_bitmap(render::vscreen, score->Width, score->Height, score->OffsetX, score->OffsetY, 0);
	}
}

void score::set(scoreStruct* score, int value)
{
	if (score)
	{
		score->Score = value;
		score->DirtyFlag = true;
	}
}


void score::update(scoreStruct* score)
{
	char scoreBuf[12]{};
	if (score && score->DirtyFlag && score->Score <= 1000000000)
	{
		score->DirtyFlag = false;
		int x = score->Width + score->OffsetX;
		int y = score->OffsetY;
		erase(score, 0);
		if (score->Score >= 0 && !render::BoxesInSidePanel())
		{
			snprintf(scoreBuf, sizeof scoreBuf, "%d", score->Score);
			for (ptrdiff_t index = strlen(scoreBuf) - 1; index >= 0; index--)
			{
				unsigned char curChar = scoreBuf[index];
				curChar -= '0';
				gdrv_bitmap8* bmp = score->CharBmp[curChar % 10u];
				x -= bmp->Width;
				int height = bmp->Height;
				int width = bmp->Width;
				if (render::background_bitmap || pb::FT2FullScreen)
					gdrv::copy_bitmap_w_transparency(render::vscreen, width, height, x, y, bmp, 0, 0);
				else
					gdrv::copy_bitmap(render::vscreen, width, height, x, y, bmp, 0, 0);
			}
		}
	}
}

void score::string_format(int score, char* str)
{
	if (score == -999)
	{
		*str = 0;
	}
	else
	{
		int scoreMillions = score % 1000000000 / 1000000;
		if (score / 1000000000 <= 0)
		{
			if (scoreMillions <= 0)
			{
				if (score % 1000000 / 1000 <= 0)
					snprintf(str, 36, "%d", score);
				else
					snprintf(str, 36, "%d,%03d", score % 1000000 / 1000, score % 1000);
			}
			else
			{
				snprintf(str, 36, "%d,%03d,%03d", scoreMillions, score % 1000000 / 1000, score % 1000);
			}
		}
		else
		{
			snprintf(
				str,
				36,
				"%d,%03d,%03d,%03d",
				score / 1000000000,
				scoreMillions,
				score % 1000000 / 1000,
				score % 1000);
		}
	}
}

void score::show_board(int player, bool playing)
{
	static std::string shown;
	auto box = pb::MissTextBox;
	auto table = pb::MainTable;
	if (!box || !table || box->Height < render::vscreen->Height / 10) // tables converted before 0.18.1 have a small one
		return;
	auto number = [](int value)
	{
		auto text = std::to_string(std::max(value, 0));
		for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3)
			text.insert(at, ",");
		return text;
	};
	std::string text;
	if (!playing)
		text = "Press F2 to start\n";
	else if (table->PlayerCount == 1)
		text = "Player 1\n" + number(table->PlayerScores[0].Score) + "\n";
	else
		for (int k = 0; k < table->PlayerCount; k++)
			text += (k == player - 1 ? "> " : "  ") + std::to_string(k + 1) + "   " + number(table->PlayerScores[k].Score) + "\n";
	auto& best = high_score::highscore_table[0];
	if (best.Score > 0)
		text += (text.empty() ? "" : "\n") + std::string("High score\n") + number(best.Score) + "  " + best.Name;
	if (text == shown && box->CurrentMessage)
		return;
	shown = text;
	box->Clear();
	if (!text.empty())
		box->Display(text.c_str(), -1.0f);
}
