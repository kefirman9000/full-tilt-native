#include "pch.h"
#include "wpc_sound.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

bool WpcSoundBoard::Load(const std::vector<std::string>& paths)
{
	for (size_t k = 0; k < 3; k++)
	{
		Roms[k].clear();
		if (k >= paths.size())
			continue;
		std::ifstream file(paths[k], std::ios::binary);
		Roms[k].assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		auto size = Roms[k].size();
		if (size < 0x10000 || size & (size - 1))
			Roms[k].clear();
	}
	return !Roms[0].empty();
}

void WpcSoundBoard::PowerOn()
{
	if (Roms[0].empty())
		return;
	Music.Reset();
	Answered = false;
	Ahead = 0;
	SampleLevel = SpeechLevel = 0;
	Reset();
}

void WpcSoundBoard::Command(uint8_t value)
{
	Latch = value;
	IrqLine = true;
}

uint8_t WpcSoundBoard::Reply(bool status)
{
	if (status)
		return Answered ? 1 : 0;
	Answered = false;
	return Answer;
}

void WpcSoundBoard::Run(int cycles)
{
	if (Roms[0].empty())
		return;
	Ahead -= cycles;
	while (Ahead < 0)
	{
		int c = Step();
		Ahead += c;
		if ((MusicIn -= c) <= 0)
		{
			MusicIn += 2000000.0 / Ym2151::Rate;
			MusicLevel = Music.Sample();
			FirqLine = Music.Irq();
		}
		// the balance of the three is by ear (APPROXIMATION)
		Sum += (MusicLevel * 1.1 + SampleLevel * 0.45 + SpeechLevel * 0.8) * Volume / 255 * c;
		Weight += c;
		if ((OutIn -= c) <= 0)
		{
			OutIn += OutStep;
			// the board's output capacitor takes off the constant part
			double now = Sum / Weight;
			Smooth = Smooth * 0.9985 + now - Before;
			Before = now;
			Out.push_back(static_cast<float>(std::max(-1.0, std::min(1.0, Smooth))));
			Sum = Weight = 0;
		}
	}
}

uint8_t WpcSoundBoard::Read(uint16_t a)
{
	if (a < 0x2000)
		return Ram[a];
	if (a >= 0xC000)
		return Roms[0][Roms[0].size() - 0x10000 + a];
	if (a >= 0x4000)
	{
		int chips = ~Bank & 0xE0;
		auto& rom = Roms[chips == 0x40 ? 1 : chips == 0x20 ? 2 : 0];
		return rom.empty() ? 0xFF : rom[((Bank & 15) * 0x8000 + a - 0x4000) & (rom.size() - 1)];
	}
	switch (a & 0xFC00)
	{
	case 0x2400: return Music.Status();
	case 0x3000: IrqLine = false; return Latch;
	default: return 0;
	}
}

void WpcSoundBoard::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
	{
		Ram[a] = v;
		return;
	}
	switch (a & 0xFC00)
	{
	case 0x2000: Bank = v; break;
	case 0x2400:
		if (a & 1)
		{
			Music.Write(MusicRegister, v);
			FirqLine = Music.Irq();
		}
		else
			MusicRegister = v;
		break;
	case 0x2800: SampleLevel = (v - 128) / 128.0f; break;
	case 0x2C00: ClockSpeech(); break;
	case 0x3400: SpeechBit = v & 1; break;
	case 0x3800: // a digital potentiometer: bit 0 the direction, bit 1 one step
		if (v & 2)
			Volume = v & 1 ? std::max(0, Volume - 1) : std::min(255, Volume + 1);
		break;
	case 0x3C00: Answer = v; Answered = true; break;
	default: break;
	}
}

void WpcSoundBoard::ClockSpeech() // HC55516: the step grows while three bits in a row are alike
{
	static const double syllable = std::exp(-1 / (0.004 * 16000)), leak = std::exp(-1 / (0.001 * 16000));
	SpeechBits = (SpeechBits << 1 | SpeechBit) & 7;
	SpeechSum = (SpeechSum + (SpeechBit ? SpeechStep : -SpeechStep)) * leak;
	double target = SpeechBits == 0 || SpeechBits == 7 ? 1.0954 : 0.0416;
	SpeechStep = SpeechStep * syllable + (1 - syllable) * target;
	SpeechLevel = static_cast<float>(std::tanh(SpeechSum * 10000 / 32768));
}
