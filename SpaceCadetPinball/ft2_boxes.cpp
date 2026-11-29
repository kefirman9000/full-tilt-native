#include "pch.h"
#include "ft2_boxes.h"

#include "fullscrn.h"
#include "ft_log.h"
#include "loader.h"
#include "GroupData.h"
#include "pb.h"
#include "score.h"
#include "table_art.h"
#include "TPinballTable.h"
#include "TTextBox.h"
#include "TTextBoxMessage.h"
#include <algorithm>

namespace
{
	std::vector<TTextBox*> Boxes;
	std::vector<int> Order; // box indexes, the last shown last
}

void ft2_boxes::Load(TPinballTable* table)
{
	Clear();
	auto list = loader::query_handle("boxes");
	if (list <= 0)
		return;
	auto records = reinterpret_cast<int16_t*>(loader::loader_table->field(list, FieldTypes::ShortArray));
	int count = records ? loader::loader_table->field_size(list, FieldTypes::ShortArray) / 2 : 0;
	for (int i = 0; i < count && i < 19; i++) // scoreman.cpp: scorelist count < MAX_BOXES
	{
		auto box = new TTextBox(table, -1);
		auto group = records[i] + fullscrn::GetResolution(); // one record per resolution (0x409b04)
		auto dims = reinterpret_cast<int16_t*>(loader::loader_table->field(group, FieldTypes::ShortArray));
		int length = dims ? loader::loader_table->field_size(group, FieldTypes::ShortArray) / 2 : 0;
		if (dims && length >= 5)
		{
			box->Font = score::load_font_group(dims[0]);
			box->OffsetX = dims[1];
			box->OffsetY = dims[2];
			box->Width = dims[3];
			box->Height = dims[4];
			box->Align = length >= 6 ? dims[5] : 0;
		}
		Boxes.push_back(box);
	}
	ftlog::Line("FT2 boxes: " + std::to_string(Boxes.size()));
	if (pb::DevDebug && getenv("FT2_BOXTEST")) // fill every box with its number, to check places and fonts
		for (int i = 0; i < Count(); i++)
			Show(i, ("BOX " + std::to_string(i)).c_str(), 1.0e9f);
}

void ft2_boxes::Clear()
{
	// The text boxes belong to the table (TPinballComponent list) and go with it
	Boxes.clear();
	Order.clear();
}

const char* ft2_boxes::PanelMessage(bool gameOver)
{
	for (auto pass = 0; pass < 2; pass++)
		for (auto it = Order.rbegin(); it != Order.rend(); ++it)
		{
			auto box = Box(*it);
			if (!box || !box->CurrentMessage)
				continue;
			auto message = box->CurrentMessage;
			bool standing = message->Time == -1.0f;
			if (pass == 0 && !standing && message->TimeLeft() > 0.0f)
				return message->Text;
			if (pass == 1 && standing && gameOver)
				return message->Text;
		}
	return nullptr;
}

void ft2_boxes::Show(int index, const char* text, float seconds)
{
	auto box = Box(index);
	if (!box)
		return;
	box->Clear();
	if (text && text[0])
		box->Display(text, seconds >= 1.0e8f ? -1.0f : seconds);
	Order.erase(std::remove(Order.begin(), Order.end(), index), Order.end());
	Order.push_back(index);
}

void ft2_boxes::ShowText(int index, int textId, float seconds)
{
	auto text = table_art::Text(textId, "");
	Show(index, text.c_str(), seconds);
}

int ft2_boxes::Count()
{
	return static_cast<int>(Boxes.size());
}

TTextBox* ft2_boxes::Box(int index)
{
	return index >= 0 && index < Count() ? Boxes[index] : nullptr;
}
