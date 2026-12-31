#include "pch.h"
#include "gts3_sound.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

namespace
{
	std::vector<uint8_t> ReadRom(const std::string& path)
	{
		std::ifstream file(path, std::ios::binary);
		return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	constexpr double MusicHertz = 4000000.0 / 64;     // the YM2151 at 4 MHz: a sample every 64 clocks
	constexpr double SpeechClock = 1000000.0;         // the OKI6295's oscillator
	constexpr double NmiBase = 250000 >> 8;           // the programmable timer: 976 Hz, divided twice (PinMAME)
}

bool Gts3Sound::Load(const std::vector<std::string>& roms)
{
	YCpu.Rom.clear();
	DCpu.Rom.clear();
	SpeechRom.assign(0x100000, 0);
	if (roms.size() < 2)
		return false;
	YCpu.Rom = ReadRom(roms[0]);
	DCpu.Rom = ReadRom(roms[1]);
	// the speech ROMs: 256 KB each, arom1 at 0 and arom2 at 0x80000, each seen twice (PinMAME's GTS3S_ROMLOAD2)
	for (size_t k = 2; k < roms.size() && k < 4; k++)
	{
		auto rom = ReadRom(roms[k]);
		for (uint32_t a = 0; a < 0x80000 && !rom.empty(); a++)
			SpeechRom[(k - 2) * 0x80000 + a] = rom[a % rom.size()];
	}
	Speech.Rom = SpeechRom.data();
	Speech.RomSize = static_cast<uint32_t>(SpeechRom.size());
	if (YCpu.Rom.size() != 0x8000 || DCpu.Rom.size() != 0x8000)
	{
		YCpu.Rom.clear();
		DCpu.Rom.clear();
		return false;
	}
	return true;
}

void Gts3Sound::PowerOn()
{
	YCpu.Board = DCpu.Board = this;
	YCpu.Y = true;
	DCpu.Y = false;
	for (Cpu* c : {&YCpu, &DCpu})
	{
		std::memset(c->Ram, 0, sizeof c->Ram);
		c->IrqLine = false;
		if (!c->Rom.empty())
			c->Reset();
	}
	Music.Reset();
	Speech.Reset();
	Speech.Bank = 0;
	Latch = NmiRate = Control = U2 = DacVolume = DacData = MusicRegister = 0;
	FirstCommand = true;
	MusicData = NmiEnable = ChipSelect = SlowSpeech = false;
	DAhead = 0;
	NmiIn = NmiPeriod();
	MusicIn = SpeechIn = OutIn = 0;
	MusicLevel = SpeechLevel = 0;
	SpeechSmooth = 0;
	Sum = Weight = Before = Smooth = 0;
	Out.clear();
}

void Gts3Sound::Command(uint8_t value)
{
	// gts80b_data_w: the first byte comes too early and is left out; the data is inverted again; 0xFF is no command
	if (FirstCommand)
	{
		FirstCommand = false;
		return;
	}
	value ^= 0xFF;
	if (value == 0xFF)
		return;
	Latch = value;
	YCpu.IrqLine = DCpu.IrqLine = true; // held until taken, or until the latch is read
}

double Gts3Sound::NmiPeriod() const
{
	int cl1 = 16 - (NmiRate & 0x0F), cl2 = 16 - (NmiRate >> 4);
	return Hertz / (NmiBase / cl1 / cl2);
}

void Gts3Sound::SetControl(uint8_t d)
{
	// G3 (LS377) at A000: D0 the timer's NMI, D5 clocks U3 from U2, D6 the OKI's /WR, D7 the YM2151's A0
	bool clocked = (d & 0x20) && !(Control & 0x20);
	bool wrote = !(d & 0x40) && (Control & 0x40);
	Control = d;
	NmiEnable = d & 0x01;
	MusicData = d & 0x80;
	if (clocked)
	{
		// U3: D2 the OKI's /CS, D3 and D6 the ROM's bank, D4 its rate (pin 7)
		ChipSelect = !(U2 & 0x04);
		Speech.Bank = (((U2 >> 2) & 2) | ((U2 >> 6) & 1)) * 0x40000u;
		SlowSpeech = !(U2 & 0x10);
	}
	if (wrote && ChipSelect)
		Speech.Write(U2);
}

uint8_t Gts3Sound::Cpu::Read(uint16_t a)
{
	if (a >= 0x8000)
	{
		if (a == 0xFFFE) // the command's interrupt is taken (MAME's HOLD_LINE)
			IrqLine = false;
		return Rom.empty() ? 0 : Rom[a - 0x8000];
	}
	if (a < 0x2000)
		return Ram[a & 0x7FF];
	if (Y)
	{
		if ((a & 0xF800) == 0x6800)
		{
			IrqLine = false;
			return Board->Latch;
		}
		if ((a & 0xF800) == 0x7000)
			Board->DCpu.Nmi();
		return 0;
	}
	if ((a & 0xC000) == 0x4000)
	{
		IrqLine = false;
		return Board->Latch;
	}
	return 0;
}

void Gts3Sound::Cpu::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
	{
		Ram[a & 0x7FF] = v;
		return;
	}
	Gts3Sound& b = *Board;
	if (!Y)
	{
		// the AD7528: its output is volume * data
		if (a == 0x8000)
			b.DacVolume = v;
		else if (a == 0x8001)
			b.DacData = v;
		return;
	}
	switch (a & 0xF800)
	{
	case 0x4000:
		if (b.MusicData)
			b.Music.Write(b.MusicRegister, v);
		else
			b.MusicRegister = v;
		break;
	case 0x6000: b.NmiRate = v; break;
	case 0x7000: b.DCpu.Nmi(); break;
	case 0x7800: b.U2 = v; break;
	default:
		if (a >= 0xA000 && a < 0xC000)
			b.SetControl(v);
		break;
	}
}

void Gts3Sound::Run(int cycles)
{
	if (YCpu.Rom.empty())
		return;
	while (cycles > 0)
	{
		int c = YCpu.Step();
		cycles -= c;
		DAhead -= c;
		while (DAhead < 0)
			DAhead += DCpu.Step();
		if ((NmiIn -= c) <= 0)
		{
			NmiIn += NmiPeriod();
			if (NmiEnable)
				YCpu.Nmi();
		}
		if ((MusicIn -= c) <= 0)
		{
			MusicIn += Hertz / MusicHertz;
			MusicLevel = Music.Sample();
		}
		if ((SpeechIn -= c) <= 0)
		{
			SpeechIn += Hertz / (SpeechClock / (SlowSpeech ? 165 : 132));
			SpeechLevel = Speech.Sample();
		}
		// the speech board's output filter, about 3.5 kHz: it takes off the steps between the OKI's samples
		// (APPROXIMATION: the part values are not known here)
		SpeechSmooth += (SpeechLevel - SpeechSmooth) * std::min(1.0, c * (2 * 3.14159265 * 3500 / Hertz));
		// PinMAME's levels: the YM2151 75, the DAC 50, the OKI 50; all of it 1.5 times, by the peaks heard in a game
		// (APPROXIMATION)
		double dac = DacVolume * DacData / 65025.0;
		Sum += (MusicLevel * 0.75 + dac * 0.5 + SpeechSmooth * 0.5) * 1.5 * c;
		Weight += c;
		if ((OutIn -= c) <= 0)
		{
			OutIn += OutStep;
			double now = Sum / Weight;
			Smooth = Smooth * 0.9985 + now - Before; // the output capacitor takes off the constant part
			Before = now;
			Out.push_back(static_cast<float>(std::max(-1.0, std::min(1.0, Smooth))));
			Sum = Weight = 0;
		}
	}
}
