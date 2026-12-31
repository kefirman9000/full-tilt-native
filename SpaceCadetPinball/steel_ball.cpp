// Polished steel ball for converted tables, see steel_ball.h
#include "pch.h"
#include "steel_ball.h"

#include "gdrv.h"

#include <cmath>
#include <map>
#include <memory>

namespace steel_ball
{
	namespace
	{
		float Step(float a, float b, float x)
		{
			float t = std::min(1.0f, std::max(0.0f, (x - a) / (b - a)));
			return t * t * (3 - 2 * t);
		}

		float Spot(float x, float y, float cx, float cy, float w, float h)
		{
			float dx = (x - cx) / w, dy = (y - cy) / h;
			return std::exp(-(dx * dx + dy * dy));
		}

		// A lamp's reflection: a white patch with a soft edge
		float Lamp(float x, float y, float cx, float cy, float w, float h)
		{
			return 1 - Step(0.62f, 1.38f, std::hypot((x - cx) / w, (y - cy) / h));
		}

		// x, y: -1 to 1 across the ball, y down. The dark room above, the lit table below, two lamps and their glow.
		float Shade(float x, float y)
		{
			float r = std::sqrt(x * x + y * y), z = std::sqrt(std::max(0.0f, 1 - r * r));
			float table = Step(-0.42f, 0.34f, y + 0.42f * x);
			float room = 0.10f + 0.16f * (1 - Step(-1.0f, -0.55f, y)) + 0.10f * z;
			float s = room * (1 - table) + (0.70f - 0.34f * Step(0.30f, 1.0f, y)) * table;
			s += 0.26f * Spot(x, y, -0.42f, 0.20f, 0.20f, 0.17f);
			s *= 1 - 0.45f * Step(0.86f, 1.0f, r);
			s += (0.42f * Spot(x, y, -0.13f, -0.60f, 0.36f, 0.27f) + 0.38f * Spot(x, y, 0.48f, -0.08f, 0.32f, 0.40f)) *
				(1 - Step(0.9f, 1.0f, r));
			float lamp = std::max(Lamp(x, y, -0.13f, -0.60f, 0.27f, 0.185f), Lamp(x, y, 0.48f, -0.08f, 0.215f, 0.29f));
			return std::min(1.0f, s * (1 - lamp) + lamp);
		}

		gdrv_bitmap8* Draw(const gdrv_bitmap8& frame)
		{
			// the round part of the table's own ball
			int x0 = frame.Width, y0 = frame.Height, x1 = 0, y1 = 0;
			for (int y = 0; y < frame.Height; y++)
				for (int x = 0; x < frame.Width; x++)
					if (frame.BmpBufPtr1[y * frame.Stride + x].Color)
					{
						x0 = std::min(x0, x);
						y0 = std::min(y0, y);
						x1 = std::max(x1, x + 1);
						y1 = std::max(y1, y + 1);
					}
			if (x1 <= x0)
				return nullptr;
			auto bmp = new gdrv_bitmap8(frame.Width, frame.Height, false, true);
			bmp->XPosition = frame.XPosition;
			bmp->YPosition = frame.YPosition;
			bmp->Resolution = frame.Resolution;
			float radiusX = (x1 - x0) / 2.0f, radiusY = (y1 - y0) / 2.0f;
			const int n = 6; // samples per pixel, each way
			for (int y = 0; y < bmp->Height; y++)
				for (int x = 0; x < bmp->Width; x++)
				{
					float sum = 0;
					int count = 0;
					for (int j = 0; j < n; j++)
						for (int i = 0; i < n; i++)
						{
							float px = (x + (i + 0.5f) / n - x0) / radiusX - 1, py = (y + (j + 0.5f) / n - y0) / radiusY - 1;
							if (px * px + py * py > 1)
								continue;
							sum += Shade(px, py);
							count++;
						}
					auto& pixel = bmp->BmpBufPtr1[y * bmp->Stride + x];
					pixel = ColorRgba{0};
					if (count * 20 < n * n * 9) // drawn without blending: the ball's or see-through
						continue;
					float s = sum / count, cool = std::max(0.0f, 1 - s * 1.6f); // the dark part a little blue
					auto tone = [](float v) { return static_cast<uint8_t>(std::max(3.0f, std::min(255.0f, v * 255 + 0.5f))); };
					pixel = ColorRgba{tone(s * (1 - 0.16f * cool)), tone(s * (1 - 0.10f * cool)), tone(s), 0xff};
				}
			return bmp;
		}

		std::map<std::string, std::vector<std::unique_ptr<gdrv_bitmap8>>> Cache; // by the frames' sizes
	}

	bool Build(const std::vector<gdrv_bitmap8*>& frames, std::vector<gdrv_bitmap8*>& out)
	{
		if (frames.empty())
			return false;
		std::string key;
		for (auto f : frames)
		{
			if (!f || !f->BmpBufPtr1 || f->Width <= 0 || f->Height <= 0)
				return false;
			key += "/" + std::to_string(f->Width) + "x" + std::to_string(f->Height);
		}
		auto& made = Cache[key];
		if (made.empty())
			for (auto f : frames)
			{
				auto bmp = Draw(*f);
				if (!bmp)
				{
					Cache.erase(key);
					return false;
				}
				made.emplace_back(bmp);
			}
		out.clear();
		for (auto& f : made)
			out.push_back(f.get());
		return true;
	}
}
