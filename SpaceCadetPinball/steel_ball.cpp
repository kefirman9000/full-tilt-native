// Balls the engine draws itself, see steel_ball.h
#include "pch.h"
#include "steel_ball.h"

#include "gdrv.h"

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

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

			void Mix(const Tone& c, float part)
			{
				part = std::min(1.0f, std::max(0.0f, part));
				R += (c.R - R) * part;
				G += (c.G - G) * part;
				B += (c.B - B) * part;
			}
			void Mix(int r, int g, int b, float part) { Mix(Tone{r / 255.0f, g / 255.0f, b / 255.0f}, part); }
			void Scale(float by)
			{
				R = std::min(1.0f, R * by);
				G = std::min(1.0f, G * by);
				B = std::min(1.0f, B * by);
			}
		};

		// Colours at places from 0 to 1, blended between
		struct Stop
		{
			float At;
			int R, G, B;
		};

		Tone Ramp(float at, const std::vector<Stop>& stops)
		{
			Tone c{stops[0].R / 255.0f, stops[0].G / 255.0f, stops[0].B / 255.0f};
			for (size_t k = 1; k < stops.size(); k++)
				c.Mix(stops[k].R, stops[k].G, stops[k].B, (at - stops[k - 1].At) / (stops[k].At - stops[k - 1].At));
			return c;
		}

		// Sums of waves in space: the patterns of moon, lava, plasma and the eye's veins
		const float MoonWaves[14][4] = {
			{1.1841f, -0.8879f, 6.5233f, 3.2660f}, {-0.6456f, -2.3286f, -1.5152f, 4.6522f},
			{-4.4597f, -0.7660f, -1.3416f, 1.8653f}, {1.5332f, 2.9252f, 4.7187f, 1.6747f},
			{-2.0821f, -1.8193f, -1.8512f, 6.0728f}, {-0.8245f, 1.9444f, 1.3902f, 3.6393f},
			{0.0299f, -0.9631f, 7.2106f, 5.8133f}, {-7.7967f, -0.0765f, -1.2477f, 2.5134f},
			{0.3747f, 2.5301f, -0.1647f, 0.5451f}, {7.3346f, -1.4366f, -2.2439f, 3.9801f},
			{1.1736f, 5.6237f, 4.9594f, 5.7495f}, {4.4516f, -3.0282f, -0.9059f, 5.0157f},
			{-4.9289f, -2.5930f, -2.1716f, 3.1085f}, {6.6465f, 3.7877f, 0.7199f, 0.7037f},
		};
		const float LavaWaves[14][4] = {
			{1.8676f, -2.6906f, 0.9573f, 5.7881f}, {-7.4551f, 3.3014f, -6.7274f, 5.3722f},
			{0.0579f, -1.3578f, -9.1139f, 1.0125f}, {6.0198f, 2.2973f, -2.5472f, 5.1419f},
			{3.4820f, -3.1428f, -3.5405f, 6.1618f}, {8.4592f, 3.5092f, 0.9709f, 5.1976f},
			{-2.6333f, -5.0490f, -3.8364f, 2.3545f}, {-3.7862f, -1.1189f, -0.0830f, 4.6149f},
			{-0.9165f, 0.2644f, -3.5994f, 3.2965f}, {-5.9754f, -4.7870f, -0.8861f, 5.0622f},
			{-3.5468f, -6.1489f, -1.2074f, 2.9071f}, {7.3758f, 0.7649f, 2.8545f, 2.7964f},
			{3.4911f, -0.1793f, 0.5573f, 4.1911f}, {-6.1069f, 8.0450f, 3.0493f, 2.8075f},
		};
		const float PlasmaWaves[14][4] = {
			{-2.7938f, -2.2456f, 0.5462f, 2.4091f}, {-1.2134f, -1.1921f, 2.8368f, 1.2240f},
			{-4.5815f, -0.5587f, 1.8696f, 1.6865f}, {-0.6860f, 6.2622f, -1.7823f, 1.6977f},
			{-2.7390f, -3.3551f, -4.4783f, 4.2539f}, {6.5712f, -0.5762f, -0.8974f, 0.4354f},
			{4.5584f, -1.9658f, 3.8543f, 5.4641f}, {3.3351f, -2.0236f, -1.0676f, 3.1170f},
			{-5.7045f, -5.6485f, 0.0756f, 2.5658f}, {-1.0719f, -5.3786f, -6.2576f, 2.2541f},
			{5.1226f, -2.2786f, 1.4141f, 2.6465f}, {1.7561f, -4.7978f, 7.4469f, 5.1895f},
			{-0.8511f, -2.0213f, 7.0891f, 3.2456f}, {-2.9777f, -1.2603f, -0.4032f, 4.9156f},
		};
		const float VeinWaves[14][4] = {
			{0.8023f, 7.9334f, -15.8033f, 0.0393f}, {5.9321f, -3.5776f, -13.5523f, 1.2454f},
			{3.7805f, -13.0565f, 7.0395f, 5.4576f}, {-1.0628f, -13.9729f, 4.2396f, 2.5732f},
			{4.3790f, 0.2793f, -5.9508f, 3.4348f}, {0.2520f, 10.2952f, 1.8258f, 4.0938f},
			{7.4479f, -6.1967f, -2.9652f, 3.1660f}, {4.5122f, -9.1965f, 6.9693f, 3.9371f},
			{-2.2689f, 6.5430f, -9.3958f, 1.1494f}, {8.4298f, -2.1608f, 13.2598f, 2.6257f},
			{-2.7110f, 11.5265f, 10.8386f, 5.4244f}, {-11.8566f, -5.0156f, 1.1555f, 1.5464f},
			{1.2452f, 0.7339f, 6.0496f, 3.4025f}, {3.2977f, 2.7811f, -9.0017f, 4.8369f},
		};
		const float Craters[9][3] = { // x, y, radius
			{-0.7344f, 0.0028f, 0.1445f}, {-0.5493f, -0.5368f, 0.1140f}, {-0.1222f, -0.3778f, 0.0992f}, {-0.2318f, -0.4998f, 0.1866f}, {0.6764f, -0.6919f, 0.1669f}, {0.1091f, 0.5970f, 0.1634f}, {0.0718f, 0.3036f, 0.1325f}, {0.2917f, 0.4873f, 0.1412f}, {0.6608f, 0.4556f, 0.1982f},
		};

		float Waves(const float (&waves)[14][4], float x, float y, float z)
		{
			float sum = 0;
			for (auto& w : waves)
				sum += std::sin(w[0] * x + w[1] * y + w[2] * z + w[3]);
			return sum / std::sqrt(7.0f);
		}

		// x, y: -1 to 1 across the ball, y down; r: from the middle; z: towards the eye

		float Light(float x, float y, float z)
		{
			return 0.30f + 0.75f * std::min(1.0f, std::max(0.0f, -0.42f * x - 0.52f * y + 0.74f * z));
		}

		Tone Shine(Tone c, float x, float y, float r, float strength = 0.95f)
		{
			c.Scale(1 - 0.5f * Step(0.84f, 1.0f, r));
			c.Mix(255, 255, 255, strength * Lamp(x, y, -0.33f, -0.42f, 0.17f, 0.13f, 0.6f));
			return c;
		}

		// Two lamps in polished metal: a room above, as dark as wanted, and the lit table below
		float Metal(float x, float y, float r, float z, float dark, float soft)
		{
			float table = Step(-0.34f - soft, 0.22f + soft, y + 0.42f * x);
			float room = dark + 0.16f * (1 - Step(-1.0f, -0.55f, y)) + 0.08f * z;
			float s = room * (1 - table) + (0.76f - 0.38f * Step(0.22f, 1.0f, y)) * table;
			s += 0.18f * Spot(x, y, -0.42f, 0.22f, 0.20f, 0.16f);
			s *= 1 - 0.55f * Step(0.84f, 1.0f, r);
			s += 0.32f * (Spot(x, y, -0.15f, -0.58f, 0.36f, 0.27f) + Spot(x, y, 0.46f, -0.06f, 0.33f, 0.40f)) *
				(1 - Step(0.9f, 1.0f, r));
			float lamp = std::max(Lamp(x, y, -0.15f, -0.58f, 0.29f, 0.20f, 0.30f), Lamp(x, y, 0.47f, -0.09f, 0.205f, 0.27f, 0.30f));
			return std::min(1.0f, std::max(0.0f, s * (1 - lamp) + lamp));
		}

		Tone Grey(float s)
		{
			float cool = std::max(0.0f, 1 - s * 1.6f); // the dark part a little blue
			return {s * (1 - 0.16f * cool), s * (1 - 0.10f * cool), s};
		}

		Tone Steel(float x, float y, float r, float z) { return Grey(Metal(x, y, r, z, 0.07f, 0.0f)); }
		Tone SoftSteel(float x, float y, float r, float z) { return Grey(Metal(x, y, r, z, 0.24f, 0.16f)); }
		Tone Satin(float x, float y, float r, float z)
		{
			return Grey(std::min(1.0f, 0.34f + 0.62f * Metal(x, y, r, z, 0.30f, 0.35f)) * (1 - 0.45f * Step(0.85f, 1.0f, r)));
		}
		Tone Gold(float x, float y, float r, float z)
		{
			static const std::vector<Stop> stops = {{0, 30, 14, 0}, {0.25f, 120, 66, 6}, {0.55f, 222, 150, 28},
			                                        {0.8f, 255, 216, 96}, {1, 255, 253, 235}};
			return Ramp(Metal(x, y, r, z, 0.24f, 0.16f), stops);
		}
		Tone Copper(float x, float y, float r, float z)
		{
			static const std::vector<Stop> stops = {{0, 24, 8, 4}, {0.25f, 104, 42, 22}, {0.55f, 202, 104, 62},
			                                        {0.8f, 250, 176, 132}, {1, 255, 248, 240}};
			return Ramp(Metal(x, y, r, z, 0.24f, 0.16f), stops);
		}

		// In the manner of Full Tilt's own ball: a warm lamp at the upper left, black beside it, a bright sickle at the
		// lower right, a dark outline
		Tone FullTilt(float x, float y, float r, bool soft)
		{
			float angle = std::atan2(y, x);
			float body = 0.86f + 0.20f * (1 - Step(0.0f, 1.1f, std::hypot(x + 0.5f, y - 0.1f)));
			Tone c{152 / 255.0f * body, 148 / 255.0f * body, 140 / 255.0f * body};
			float ring = (std::hypot(x + 0.22f, y + 0.20f) - 0.42f) / 0.15f;
			c.Mix(66, 58, 76, 0.75f * std::exp(-ring * ring) * (1 - Step(0.62f, 0.95f, r)));
			c.Mix(10, 14, 16, Step(0.06f, 0.16f, x - 0.06f * y) * (1 - Step(0.60f, 0.72f, r)) * Step(-0.62f, -0.50f, y) *
			      (1 - Step(0.10f, 0.24f, y + 0.35f * x)));
			if (soft)
				c.Mix(74, 70, 84, 0.85f * Step(-0.02f, 0.22f, x - 0.06f * y) * (1 - Step(0.52f, 0.76f, r)) *
				      Step(-0.70f, -0.42f, y) * (1 - Step(0.02f, 0.28f, y + 0.35f * x)));
			c.Mix(238, 226, 222, 0.95f * Step(-0.05f, 0.30f, angle) * (1 - Step(1.45f, 1.95f, angle)) * Step(0.44f, 0.56f, r) *
			      (1 - Step(0.76f, 0.86f, r)));
			float inner = (r - 0.50f) / 0.06f;
			c.Mix(160, 205, 205, 0.8f * Step(-0.05f, 0.2f, angle) * (1 - Step(1.2f, 1.8f, angle)) * std::exp(-inner * inner));
			c.Mix(232, 205, 198, 1.1f * Spot(x, y, -0.28f, -0.27f, 0.25f, 0.25f));
			c.Mix(255, 255, 255, Lamp(x, y, -0.28f, -0.27f, 0.14f, 0.14f, 0.4f));
			c.Mix(62, 55, 72, Step(0.84f, 0.95f, r));
			return c;
		}
		Tone Classic(float x, float y, float r, float) { return FullTilt(x, y, r, false); }
		Tone SoftClassic(float x, float y, float r, float) { return FullTilt(x, y, r, true); }

		Tone Eight(float x, float y, float r, float z)
		{
			float dark = 0.09f * 1.3f * Light(x, y, z);
			Tone c{dark, dark, dark};
			c.Mix(244, 240, 228, 1 - Step(0.94f, 1.06f, std::hypot(x - 0.10f, y - 0.08f) / 0.50f));
			float line = std::min(std::fabs(std::hypot(x - 0.10f, y + 0.07f) - 0.105f),
			                      std::fabs(std::hypot((x - 0.10f) / 1.12f, y - 0.20f) - 0.135f));
			c.Mix(18, 18, 18, 1 - Step(0.035f, 0.065f, line));
			return Shine(c, x, y, r);
		}
		Tone Moon(float x, float y, float r, float z)
		{
			static const std::vector<Stop> stops = {{0, 120, 120, 128}, {1, 214, 212, 204}};
			auto c = Ramp(Step(-1.0f, 1.0f, Waves(MoonWaves, x, y, z)), stops);
			for (auto& crater : Craters)
			{
				float d = std::hypot(x - crater[0], y - crater[1]) / crater[2], rim = (d - 1.05f) / 0.16f;
				c.Scale(1 - 0.38f * (1 - Step(0.7f, 1.0f, d)));
				float lit = y > crater[1] ? 0.16f * std::exp(-rim * rim) : 0;
				c = {c.R + lit, c.G + lit, c.B + lit};
			}
			c.Scale(Light(x, y, z));
			c.Scale(1 - 0.4f * Step(0.85f, 1.0f, r));
			return c;
		}
		Tone Lava(float x, float y, float r, float z)
		{
			static const std::vector<Stop> stops = {{0, 255, 246, 170}, {0.14f, 255, 168, 24}, {0.32f, 206, 44, 6},
			                                        {0.5f, 74, 16, 10}, {1, 30, 16, 18}};
			return Shine(Ramp(std::min(1.0f, std::fabs(Waves(LavaWaves, x, y, z)) / 1.1f), stops), x, y, r, 0.35f);
		}
		Tone Disco(float x, float y, float r, float z)
		{
			float up = std::asin(std::min(1.0f, std::max(-1.0f, y))) / 0.30f + 0.5f, row = std::floor(up);
			float mirrors = std::max(1.0f, std::round(std::cos(row * 0.30f) * 10));
			float round = std::atan2(x, std::max(z, 0.001f)) * mirrors / 3.14159f + 0.5f, column = std::floor(round);
			double whole;
			auto chance = static_cast<float>(std::modf(std::fabs(std::sin(row * 12.9898 + column * 78.233) * 43758.5453), &whole));
			float light = Light(x, y, z), s = std::min(1.0f, 0.22f + 0.55f * chance * light + (chance > 0.6f ? 0.35f * light : 0));
			float hue = chance * 7.3f - std::floor(chance * 7.3f);
			auto tint = [hue, s](int k) { return s * (0.75f + 0.25f * std::cos(6.28f * (hue + k / 3.0f))); };
			Tone c{tint(0), tint(1), tint(2)};
			c.Scale(1 - 0.6f * Step(0.72f, 1.0f, std::max(std::fabs(up - row - 0.5f), std::fabs(round - column - 0.5f)) * 2));
			c.Scale(1 - 0.4f * Step(0.88f, 1.0f, r));
			return c;
		}
		Tone Crystal(float x, float y, float r, float)
		{
			static const std::vector<Stop> stops = {{0, 38, 64, 116}, {1, 150, 206, 236}};
			auto c = Ramp(Step(-1.0f, 1.0f, y), stops);
			float angle = std::atan2(y, x);
			auto tint = [angle, r](int k) { return 0.62f + 0.30f * std::cos(angle + 4 * r + k * 2.09f); };
			c.Mix(Tone{tint(0), tint(1), tint(2)}, Step(0.55f, 1.0f, r));
			c.Mix(235, 250, 255, 0.8f * Spot(x, y, 0.32f, 0.42f, 0.26f, 0.18f));
			return Shine(c, x, y, r);
		}
		Tone Beach(float x, float y, float r, float z)
		{
			static const Tone panels[6] = {{0.933f, 0.18f, 0.18f}, {0.98f, 0.98f, 0.965f}, {0.149f, 0.47f, 0.902f},
			                               {0.98f, 0.98f, 0.965f}, {0.988f, 0.8f, 0.118f}, {0.98f, 0.98f, 0.965f}};
			float angle = std::atan2(y - 0.25f, x + 0.28f * z - 0.30f);
			auto c = panels[static_cast<int>(std::floor((angle + 3.14159f) / 6.28319f * 6)) % 6];
			c.Mix(250, 250, 246, 1 - Step(0.10f, 0.13f, std::hypot(x - 0.12f, y - 0.30f)));
			c.Scale(Light(x, y, z));
			return Shine(c, x, y, r);
		}
		Tone Plasma(float x, float y, float r, float z)
		{
			static const std::vector<Stop> stops = {{0, 22, 4, 48}, {0.3f, 96, 20, 170}, {0.65f, 214, 70, 255}, {1, 255, 232, 255}};
			float n = Waves(PlasmaWaves, x, y, z), thin = n / 0.10f, wide = n / 0.34f;
			auto c = Ramp(std::min(1.0f, std::exp(-thin * thin) + 0.45f * std::exp(-wide * wide) + 0.25f * (1 - r)), stops);
			c.Mix(150, 90, 255, 0.6f * Step(0.82f, 1.0f, r));
			return c;
		}
		Tone Eye(float x, float y, float r, float z)
		{
			static const std::vector<Stop> stops = {{0, 150, 230, 120}, {0.7f, 40, 150, 90}, {1, 8, 60, 50}};
			Tone c{246 / 255.0f, 240 / 255.0f, 232 / 255.0f};
			c.Scale(Light(x, y, z));
			float vein = Waves(VeinWaves, x, y, z) / 0.10f;
			c.Mix(214, 60, 54, 0.5f * std::exp(-vein * vein) * Step(0.55f, 0.95f, r));
			float d = std::hypot(x - 0.06f, y - 0.06f), angle = std::atan2(y - 0.06f, x - 0.06f);
			c.Mix(Ramp(std::min(1.0f, std::max(0.0f, d / 0.42f + 0.10f * std::sin(angle * 17))), stops), 1 - Step(0.40f, 0.44f, d));
			c.Mix(8, 8, 10, 1 - Step(0.19f, 0.22f, d));
			return Shine(c, x, y, r);
		}

		using Painter = Tone (*)(float x, float y, float r, float z);
		struct Kind
		{
			const char* Style;
			const char* Label;
			Painter Paint;
		};
		const Kind Kinds[] = { // the first is the standard one of converted tables
			{"steel", "Steel", Steel}, {"steel_soft", "Steel, Softer", SoftSteel}, {"steel_satin", "Satin Steel", Satin},
			{"classic_dark", "Full Tilt Style", Classic}, {"classic", "Full Tilt Style, Softer", SoftClassic},
			{"gold", "Gold", Gold}, {"copper", "Copper", Copper}, {"eight", "Eight Ball", Eight}, {"moon", "Moon", Moon},
			{"lava", "Lava", Lava}, {"disco", "Disco Ball", Disco}, {"crystal", "Crystal", Crystal},
			{"beach", "Beach Ball", Beach}, {"plasma", "Plasma", Plasma}, {"eye", "Eyeball", Eye},
		};

		const Kind* Find(const std::string& style)
		{
			for (auto& k : Kinds)
				if (style == k.Style)
					return &k;
			return nullptr;
		}

		gdrv_bitmap8* Draw(const gdrv_bitmap8& frame, Painter paint)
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
							float r2 = px * px + py * py;
							if (r2 > 1)
								continue;
							auto c = paint(px, py, std::sqrt(r2), std::sqrt(1 - r2));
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

	const std::vector<std::string>& Styles()
	{
		static std::vector<std::string> styles;
		if (styles.empty())
			for (auto& k : Kinds)
				styles.emplace_back(k.Style);
		return styles;
	}

	const char* Label(const std::string& style)
	{
		auto kind = Find(style);
		return kind ? kind->Label : nullptr;
	}

	bool Build(const std::string& style, const std::vector<gdrv_bitmap8*>& frames, std::vector<gdrv_bitmap8*>& out)
	{
		if (frames.empty())
			return false;
		auto kind = Find(style);
		if (!kind)
			kind = &Kinds[0];
		std::string key = kind->Style;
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
				auto bmp = Draw(*f, kind->Paint);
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
