#include "pch.h"
#include "oki6295.h"

#include <algorithm>
#include <cmath>

namespace
{
	// attenuation 0..8: 0 to -24 dB in steps of 3; the rest are silent (MAME's s_volume_table)
	const int VolumeTable[16] = {0x20, 0x16, 0x10, 0x0B, 0x08, 0x06, 0x04, 0x03, 0x02, 0, 0, 0, 0, 0, 0, 0};
	const int IndexShift[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

	struct Table
	{
		int Diff[49 * 16];
		Table()
		{
			// the step of index i is floor(16 * 1.1^i); a nibble is sign, step, step/2, step/4, plus step/8
			for (int step = 0; step <= 48; step++)
			{
				int value = static_cast<int>(std::floor(16.0 * std::pow(11.0 / 10.0, step)));
				for (int nibble = 0; nibble < 16; nibble++)
					Diff[step * 16 + nibble] = (nibble & 8 ? -1 : 1) *
						(value * (nibble >> 2 & 1) + value / 2 * (nibble >> 1 & 1) + value / 4 * (nibble & 1) + value / 8);
			}
		}
	};
	const Table Steps;
}

void Oki6295::Reset()
{
	for (auto& v : Voices)
		v = Voice();
	Command = -1;
}

uint8_t Oki6295::Byte(uint32_t offset) const
{
	uint32_t a = Bank + (offset & 0x3FFFF);
	return Rom && a < RomSize ? Rom[a] : 0;
}

int Oki6295::Decode(Voice& v, int nibble)
{
	v.Signal = std::max(-2048, std::min(2047, v.Signal + Steps.Diff[v.Step * 16 + nibble]));
	v.Step = std::max(0, std::min(48, v.Step + IndexShift[nibble & 7]));
	return v.Signal;
}

void Oki6295::Write(uint8_t data)
{
	if (Command != -1)
	{
		// the second byte of a start: which voices, how loud
		int voices = data >> 4;
		uint32_t at = Command * 8;
		uint32_t start = (Byte(at) << 16 | Byte(at + 1) << 8 | Byte(at + 2)) & 0x3FFFF;
		uint32_t stop = (Byte(at + 3) << 16 | Byte(at + 4) << 8 | Byte(at + 5)) & 0x3FFFF;
		for (int i = 0; i < 4; i++, voices >>= 1)
			if (voices & 1)
			{
				Voice& v = Voices[i];
				if (!v.Playing && start < stop) // a voice that plays already goes on (as the chip)
				{
					v.Playing = true;
					v.Start = start;
					v.Count = 2 * (stop - start + 1);
					v.At = 0;
					v.Signal = -2;
					v.Step = 0;
					v.Volume = VolumeTable[data & 0x0F];
				}
			}
		Command = -1;
	}
	else if (data & 0x80)
		Command = data & 0x7F;
	else
	{
		int voices = data >> 3;
		for (int i = 0; i < 4; i++, voices >>= 1)
			if (voices & 1)
				Voices[i].Playing = false;
	}
}

uint8_t Oki6295::Status() const
{
	uint8_t s = 0xF0;
	for (int i = 0; i < 4; i++)
		if (Voices[i].Playing)
			s |= 1 << i;
	return s;
}

float Oki6295::Sample()
{
	int sum = 0;
	for (auto& v : Voices)
		if (v.Playing)
		{
			// the high nibble of a byte first
			int nibble = Byte(v.Start + v.At / 2) >> ((v.At & 1) ? 0 : 4) & 0x0F;
			sum += Decode(v, nibble) * v.Volume / 2;
			if (++v.At >= v.Count)
				v.Playing = false;
		}
	return sum / 32768.0f;
}
