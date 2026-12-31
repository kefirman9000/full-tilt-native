#pragma once

#include <cstdint>
#include <vector>

// The OKI MSM6295: four voices that play 4 bit ADPCM phrases from a ROM, after MAME's okim6295 and okiadpcm.
// A phrase is started with two bytes (0x80 | phrase, then the voices in the high nibble and the attenuation in the low
// one) and stopped with one (the voices in bits 3-6). Its table is at 8 * phrase: start and end, 18 bits each.
class Oki6295
{
public:
	void Reset();
	void Write(uint8_t value);
	uint8_t Status() const; // a bit for each voice that plays
	float Sample();         // the next one, about -1..1, at the chip's rate (clock / 132, or / 165 with pin 7 low)
	const uint8_t* Rom = nullptr;
	uint32_t RomSize = 0, Bank = 0; // the ROM and where its 256 KB window starts

private:
	struct Voice
	{
		bool Playing = false;
		uint32_t Start = 0, Count = 0, At = 0; // in nibbles
		int Signal = -2, Step = 0, Volume = 0;
	};
	Voice Voices[4];
	int Command = -1;
	uint8_t Byte(uint32_t offset) const;
	int Decode(Voice& voice, int nibble);
};
