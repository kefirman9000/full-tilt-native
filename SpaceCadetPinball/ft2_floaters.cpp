#include "pch.h"
#include "ft2_floaters.h"

#include "fullscrn.h"
#include "GroupData.h"
#include "loader.h"
#include "pb.h"
#include "render.h"
#include "score.h"
#include "table_art.h"
#include "TPinballComponent.h"
#include "TPinballTable.h"
#include "TTextBox.h"
#include "TTextBoxMessage.h"

namespace
{
	std::vector<TTextBox*> Pool; // floater.cpp keeps up to 60; the oldest is reused when all are up
	std::vector<int> Owner;      // the handle each box shows now
	size_t Next = 0;
	int Serial = 0;
	score_msg_font_type* Fonts[2]{};
	int ScreenW = 640, ScreenH = 480;

	int TextWidth(const char* text, score_msg_font_type* font)
	{
		int width = 0;
		for (auto c = text; *c; c++)
			if (auto bmp = font->Chars[*c & 0x7F])
				width += bmp->Width + font->GapWidth;
		return width;
	}
}

void ft2_floaters::Load(TPinballTable* table)
{
	Clear();
	auto list = loader::query_handle("fonts"); // fontman.cpp: the table's fonts
	if (list > 0)
	{
		auto fonts = reinterpret_cast<int16_t*>(loader::loader_table->field(list, FieldTypes::ShortArray));
		int count = fonts ? loader::loader_table->field_size(list, FieldTypes::ShortArray) / 2 : 0;
		for (int i = 0; i < 2 && i < count; i++)
			Fonts[i] = score::load_font_group(fonts[i]);
	}
	for (int i = 0; i < 16; i++)
	{
		Pool.push_back(new TTextBox(table, -1));
		Owner.push_back(0);
	}
	if (render::vscreen)
	{
		ScreenW = render::vscreen->Width;
		ScreenH = render::vscreen->Height;
	}
}

void ft2_floaters::Clear()
{
	Pool.clear(); // the text boxes belong to the table
	Owner.clear();
	Next = 0;
	delete Fonts[0];
	delete Fonts[1];
	Fonts[0] = Fonts[1] = nullptr;
}

int ft2_floaters::EmitText(int style, TPinballComponent* part, const char* text, int dx, int dy, float seconds)
{
	auto font = Fonts[style == 2 ? 1 : 0];
	if (!font || !text || !text[0] || Pool.empty())
		return 0;
	// Where: the middle of the part's picture (+0x1d), else of the screen; then the part's own offset (0x409f3c)
	int x = ScreenW / 2, y = ScreenH / 2;
	if (part && part->RenderSprite)
	{
		auto& r = part->RenderSprite->BmpRect;
		x = r.XPosition + r.Width / 2;
		y = r.YPosition + r.Height / 2;
	}
	if (part && part->GroupIndex >= 0)
		if (auto offset = loader::query_float_attribute(part->GroupIndex, 0, 1900 + fullscrn::GetResolution()))
		{
			x += static_cast<int>(offset[0]);
			y += static_cast<int>(offset[1]);
		}
	x += dx;
	y += dy;
	// The oldest floater that is not held up for good makes room
	size_t slot = Next;
	for (size_t i = 0; i < Pool.size(); i++)
	{
		auto candidate = (Next + i) % Pool.size();
		auto message = Pool[candidate]->CurrentMessage;
		if (!message || message->Time != -1.0f)
		{
			slot = candidate;
			break;
		}
	}
	Next = (slot + 1) % Pool.size();
	auto box = Pool[slot];
	box->Clear();
	Owner[slot] = ++Serial;
	box->Font = font;
	box->Width = TextWidth(text, font) + 2;
	box->Height = font->Height;
	box->OffsetX = std::max(0, std::min(x - box->Width / 2, ScreenW - box->Width)); // floater.cpp: centred
	box->OffsetY = std::max(0, std::min(y - box->Height / 2, ScreenH - box->Height));
	box->Display(text, seconds >= 1.0e8f ? -1.0f : seconds);
	return Owner[slot];
}

void ft2_floaters::Release(int& floater)
{
	if (!floater)
		return;
	for (size_t i = 0; i < Pool.size(); i++)
		if (Owner[i] == floater)
		{
			Pool[i]->Clear();
			Owner[i] = 0;
		}
	floater = 0;
}

int ft2_floaters::EmitTextId(int style, TPinballComponent* part, int textId, int dx, int dy, float seconds)
{
	auto text = table_art::Text(textId, "");
	return EmitText(style, part, text.c_str(), dx, dy, seconds);
}

void ft2_floaters::EmitScore(TPinballComponent* part, int points)
{
	// The spread is 13 / 16 / 20 pixels by resolution (0x40a374)
	int spread = fullscrn::GetResolution() == 0 ? 13 : fullscrn::GetResolution() == 1 ? 16 : 20;
	int ox = rand() % (2 * spread) - spread;
	int oy = rand() % (2 * spread) - spread;
	EmitText(2, part, std::to_string(points).c_str(), ox, oy, 0.4f);
}
