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

namespace
{
	std::vector<TTextBox*> Pool; // floater.cpp keeps up to 60; the oldest is reused when all are up
	size_t Next = 0;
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
	for (int i = 0; i < 12; i++)
		Pool.push_back(new TTextBox(table, -1));
	if (render::vscreen)
	{
		ScreenW = render::vscreen->Width;
		ScreenH = render::vscreen->Height;
	}
}

void ft2_floaters::Clear()
{
	Pool.clear(); // the text boxes belong to the table
	Next = 0;
	delete Fonts[0];
	delete Fonts[1];
	Fonts[0] = Fonts[1] = nullptr;
}

void ft2_floaters::EmitText(int style, TPinballComponent* part, const char* text, int dx, int dy, float seconds)
{
	auto font = Fonts[style == 2 ? 1 : 0];
	if (!font || !text || !text[0] || Pool.empty())
		return;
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
	auto box = Pool[Next];
	Next = (Next + 1) % Pool.size();
	box->Clear();
	box->Font = font;
	box->Width = TextWidth(text, font) + 2;
	box->Height = font->Height;
	box->OffsetX = std::max(0, std::min(x - box->Width / 2, ScreenW - box->Width)); // floater.cpp: centred
	box->OffsetY = std::max(0, std::min(y - box->Height / 2, ScreenH - box->Height));
	box->Display(text, seconds);
}

void ft2_floaters::EmitTextId(int style, TPinballComponent* part, int textId, int dx, int dy, float seconds)
{
	auto text = table_art::Text(textId, "");
	EmitText(style, part, text.c_str(), dx, dy, seconds);
}

void ft2_floaters::EmitScore(TPinballComponent* part, int points)
{
	// The spread is 13 / 16 / 20 pixels by resolution (0x40a374)
	int spread = fullscrn::GetResolution() == 0 ? 13 : fullscrn::GetResolution() == 1 ? 16 : 20;
	int ox = rand() % (2 * spread) - spread;
	int oy = rand() % (2 * spread) - spread;
	EmitText(2, part, std::to_string(points).c_str(), ox, oy, 0.4f);
}
