#include "pch.h"
#include "old_look.h"

#include "loader.h"
#include "options.h"
#include "pb.h"
#include "render.h"
#include "TPinballTable.h"

#include <algorithm>
#include <vector>

namespace
{
	const void* MadeFor = nullptr; // the table the palette was chosen from
	ColorRgba Nearest[32 * 32 * 32];
	std::vector<ColorRgba> Out, Small;

	struct Count
	{
		int Color[3]; // 0..31
		int Weight;
	};

	void AddPixels(std::vector<int>& histogram, const gdrv_bitmap8* bmp, int every)
	{
		if (!bmp || !bmp->BmpBufPtr1)
			return;
		for (int y = 0; y < bmp->Height; y += every)
			for (int x = y / every % 2; x < bmp->Width; x += every)
			{
				auto c = bmp->BmpBufPtr1[y * bmp->Stride + x];
				histogram[(c.GetRed() >> 3) << 10 | (c.GetGreen() >> 3) << 5 | c.GetBlue() >> 3]++;
			}
	}

	bool ChoosePalette() // median cut over the table's picture and those of its lamps and parts
	{
		std::vector<int> histogram(32 * 32 * 32);
		AddPixels(histogram, render::background_bitmap, 1);
		for (auto part : pb::MainTable->ComponentList)
			if (part->ListBitmap)
				for (auto& picture : *part->ListBitmap)
					AddPixels(histogram, picture.Bmp, 2);
		std::vector<Count> colors;
		for (int k = 0; k < 32 * 32 * 32; k++)
			if (histogram[k])
				// rare colours count for more than their number: small lamps want theirs too
				colors.push_back({{k >> 10, k >> 5 & 31, k & 31}, static_cast<int>(std::sqrt(static_cast<float>(histogram[k])) * 4) + 1});
		if (colors.size() < 100) // the pictures are not ready yet
			return false;
		struct Box
		{
			size_t From, To;
			int Axis, Size;
			long long Weight;
		};
		auto measure = [&](size_t from, size_t to)
		{
			Box box{from, to, 0, 0, 0};
			int low[3] = {31, 31, 31}, high[3] = {0, 0, 0};
			for (size_t k = from; k < to; k++)
			{
				box.Weight += colors[k].Weight;
				for (int c = 0; c < 3; c++)
				{
					low[c] = std::min(low[c], colors[k].Color[c]);
					high[c] = std::max(high[c], colors[k].Color[c]);
				}
			}
			for (int c = 0; c < 3; c++)
				if (high[c] - low[c] > box.Size)
				{
					box.Size = high[c] - low[c];
					box.Axis = c;
				}
			return box;
		};
		std::vector<Box> boxes;
		boxes.push_back(measure(0, colors.size()));
		while (boxes.size() < 240)
		{
			auto widest = std::max_element(boxes.begin(), boxes.end(), [](const Box& a, const Box& b)
			{
				return a.Size * a.Weight < b.Size * b.Weight;
			});
			if (!widest->Size)
				break;
			auto box = *widest;
			std::sort(colors.begin() + box.From, colors.begin() + box.To, [&](const Count& a, const Count& b)
			{
				return a.Color[box.Axis] < b.Color[box.Axis];
			});
			long long half = 0;
			auto cut = box.From;
			while (cut < box.To - 1 && half < box.Weight / 2)
				half += colors[cut++].Weight;
			cut = std::max(cut, box.From + 1);
			*widest = measure(box.From, cut);
			boxes.push_back(measure(cut, box.To));
		}
		std::vector<ColorRgba> palette;
		for (auto& box : boxes)
		{
			long long sum[3] = {};
			for (auto k = box.From; k < box.To; k++)
				for (int c = 0; c < 3; c++)
					sum[c] += static_cast<long long>(colors[k].Color[c]) * colors[k].Weight;
			auto part = [&](int c) { return static_cast<uint8_t>(sum[c] * 255 / (box.Weight * 31)); };
			palette.push_back(ColorRgba(part(0), part(1), part(2), 255));
		}
		for (int k = 0; k < 16; k++)
			palette.push_back(ColorRgba(static_cast<uint8_t>(k * 17), static_cast<uint8_t>(k * 17), static_cast<uint8_t>(k * 17), 255));

		for (int k = 0; k < 32 * 32 * 32; k++)
		{
			int r = (k >> 10) * 255 / 31, g = (k >> 5 & 31) * 255 / 31, b = (k & 31) * 255 / 31, best = 1 << 30;
			for (auto color : palette)
			{
				int dr = r - color.GetRed(), dg = g - color.GetGreen(), db = b - color.GetBlue();
				int away = 3 * dr * dr + 5 * dg * dg + 2 * db * db;
				if (away < best)
				{
					best = away;
					Nearest[k] = color;
				}
			}
		}
		return true;
	}

	void Dither(const ColorRgba* source, int width, int height, int stride, ColorRgba* out)
	{
		static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
		for (int y = 0; y < height; y++)
			for (int x = 0; x < width; x++)
			{
				auto c = source[y * stride + x];
				int shift = (bayer[y & 3][x & 3] * 2 - 15) * 3 / 4; // -11..11
				auto part = [shift](int v) { return std::max(0, std::min(255, v + shift)) >> 3; };
				out[y * width + x] = Nearest[part(c.GetRed()) << 10 | part(c.GetGreen()) << 5 | part(c.GetBlue())];
			}
	}
}

bool old_look::On()
{
	return pb::VpxTable && options::Options.OldLook.V > 0;
}

ColorRgba* old_look::Apply(const ColorRgba* source, int width, int height, int stride)
{
	Out.resize(static_cast<size_t>(width) * height);
	if (MadeFor != pb::MainTable || !MadeFor)
	{
		if (!pb::MainTable || !ChoosePalette())
		{
			for (int y = 0; y < height; y++)
				std::copy(source + y * stride, source + y * stride + width, Out.begin() + y * width);
			return Out.data();
		}
		MadeFor = pb::MainTable;
	}
	constexpr int wide = 640, high = 480;
	if (options::Options.OldLook.V < 2 || width <= wide)
	{
		Dither(source, width, height, stride, Out.data());
		return Out.data();
	}
	// the mean of the pixels that fall into each of the 640 x 480, dithered there, then shown as blocks
	Small.resize(wide * high * 2);
	for (int y = 0; y < high; y++)
	{
		int y0 = y * height / high, y1 = std::max((y + 1) * height / high, y0 + 1);
		for (int x = 0; x < wide; x++)
		{
			int x0 = x * width / wide, x1 = std::max((x + 1) * width / wide, x0 + 1);
			int r = 0, g = 0, b = 0, n = (y1 - y0) * (x1 - x0);
			for (int v = y0; v < y1; v++)
				for (int u = x0; u < x1; u++)
				{
					auto c = source[v * stride + u];
					r += c.GetRed();
					g += c.GetGreen();
					b += c.GetBlue();
				}
			Small[y * wide + x] = ColorRgba(static_cast<uint8_t>(r / n), static_cast<uint8_t>(g / n), static_cast<uint8_t>(b / n), 255);
		}
	}
	auto small = Small.data() + wide * high;
	Dither(Small.data(), wide, high, wide, small);
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
			Out[static_cast<size_t>(y) * width + x] = small[y * high / height * wide + x * wide / width];
	return Out.data();
}
