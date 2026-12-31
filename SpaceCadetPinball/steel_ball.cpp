// The balls of converted tables, see steel_ball.h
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
		float Lamp(float x, float y, float cx, float cy, float w, float h, float soft)
		{
			return 1 - Step(1 - soft, 1 + soft, std::hypot((x - cx) / w, (y - cy) / h));
		}

		struct Tone
		{
			float R, G, B; // 0 to 1

			void Mix(int r, int g, int b, float part)
			{
				part = std::min(1.0f, std::max(0.0f, part));
				R += (r / 255.0f - R) * part;
				G += (g / 255.0f - G) * part;
				B += (b / 255.0f - B) * part;
			}
		};

		// x, y: -1 to 1 across the ball, y down

		// Polished steel: the dark room above, the lit table below, two lamps and their glow
		Tone Steel(float x, float y)
		{
			float r = std::sqrt(x * x + y * y), z = std::sqrt(std::max(0.0f, 1 - r * r));
			float table = Step(-0.50f, 0.38f, y + 0.42f * x);
			float room = 0.24f + 0.16f * (1 - Step(-1.0f, -0.55f, y)) + 0.08f * z;
			float s = room * (1 - table) + (0.76f - 0.38f * Step(0.22f, 1.0f, y)) * table;
			s += 0.18f * Spot(x, y, -0.42f, 0.22f, 0.20f, 0.16f);
			s *= 1 - 0.55f * Step(0.84f, 1.0f, r);
			s += 0.32f * (Spot(x, y, -0.15f, -0.58f, 0.36f, 0.27f) + Spot(x, y, 0.46f, -0.06f, 0.33f, 0.40f)) *
				(1 - Step(0.9f, 1.0f, r));
			float lamp = std::max(Lamp(x, y, -0.15f, -0.58f, 0.29f, 0.20f, 0.32f), Lamp(x, y, 0.47f, -0.09f, 0.205f, 0.27f, 0.32f));
			s = std::min(1.0f, s * (1 - lamp) + lamp);
			float cool = std::max(0.0f, 1 - s * 1.6f); // the dark part a little blue
			return {s * (1 - 0.14f * cool), s * (1 - 0.09f * cool), s};
		}

		// In the manner of Full Tilt's own ball: a warm lamp at the upper left, black beside it, a bright sickle at the
		// lower right, a dark outline
		Tone Classic(float x, float y)
		{
			float r = std::sqrt(x * x + y * y), angle = std::atan2(y, x);
			float body = 0.86f + 0.20f * (1 - Step(0.0f, 1.1f, std::hypot(x + 0.5f, y - 0.1f)));
			Tone c{152 / 255.0f * body, 148 / 255.0f * body, 140 / 255.0f * body};
			float ring = (std::hypot(x + 0.22f, y + 0.20f) - 0.42f) / 0.15f;
			c.Mix(66, 58, 76, 0.75f * std::exp(-ring * ring) * (1 - Step(0.62f, 0.95f, r)));
			c.Mix(10, 14, 16, Step(0.06f, 0.16f, x - 0.06f * y) * (1 - Step(0.60f, 0.72f, r)) * Step(-0.62f, -0.50f, y) *
			      (1 - Step(0.10f, 0.24f, y + 0.35f * x)));
			c.Mix(74, 70, 84, 0.85f * Step(-0.02f, 0.22f, x - 0.06f * y) * (1 - Step(0.52f, 0.76f, r)) * Step(-0.70f, -0.42f, y) *
			      (1 - Step(0.02f, 0.28f, y + 0.35f * x))); // softer than on Full Tilt's: not a hole
			c.Mix(238, 226, 222, 0.95f * Step(-0.05f, 0.30f, angle) * (1 - Step(1.45f, 1.95f, angle)) * Step(0.44f, 0.56f, r) *
			      (1 - Step(0.76f, 0.86f, r)));
			float inner = (r - 0.50f) / 0.06f;
			c.Mix(160, 205, 205, 0.8f * Step(-0.05f, 0.2f, angle) * (1 - Step(1.2f, 1.8f, angle)) * std::exp(-inner * inner));
			c.Mix(232, 205, 198, 1.1f * Spot(x, y, -0.28f, -0.27f, 0.25f, 0.25f));
			c.Mix(255, 255, 255, Lamp(x, y, -0.28f, -0.27f, 0.14f, 0.14f, 0.4f));
			c.Mix(62, 55, 72, Step(0.84f, 0.95f, r));
			return c;
		}

		gdrv_bitmap8* Draw(const gdrv_bitmap8& frame, bool classic)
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
					Tone sum{0, 0, 0};
					int count = 0;
					for (int j = 0; j < n; j++)
						for (int i = 0; i < n; i++)
						{
							float px = (x + (i + 0.5f) / n - x0) / radiusX - 1, py = (y + (j + 0.5f) / n - y0) / radiusY - 1;
							if (px * px + py * py > 1)
								continue;
							auto c = classic ? Classic(px, py) : Steel(px, py);
							sum.R += c.R;
							sum.G += c.G;
							sum.B += c.B;
							count++;
						}
					auto& pixel = bmp->BmpBufPtr1[y * bmp->Stride + x];
					pixel = ColorRgba{0};
					if (count * 20 < n * n * 9) // drawn without blending: the ball's or see-through
						continue;
					auto tone = [count](float v) { return static_cast<uint8_t>(std::max(3.0f, std::min(255.0f, v / count * 255 + 0.5f))); };
					pixel = ColorRgba{tone(sum.R), tone(sum.G), tone(sum.B), 0xff};
				}
			return bmp;
		}

		std::map<std::string, std::vector<std::unique_ptr<gdrv_bitmap8>>> Cache; // by kind and the frames' sizes
	}

	bool Build(bool classic, const std::vector<gdrv_bitmap8*>& frames, std::vector<gdrv_bitmap8*>& out)
	{
		if (frames.empty())
			return false;
		std::string key = classic ? "classic" : "steel";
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
				auto bmp = Draw(*f, classic);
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
