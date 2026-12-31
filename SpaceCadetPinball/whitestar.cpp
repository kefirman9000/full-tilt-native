#include "pch.h"
#include "whitestar.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace
{
	constexpr int Hertz = 2000000;
	constexpr int GameFirq = Hertz / 976;   // its clock: switches, lamps and coils are worked from it
	constexpr int FrameEvery = Hertz / 80;  // the display chip's end of picture
	constexpr int SoundFirq = Hertz / 489;
	constexpr int LampEvery = 64000;
	constexpr int CoilHold = Hertz / 25;    // a coil that is pulsed quickly counts as held

	std::vector<uint8_t> ReadFile(const std::string& path)
	{
		std::ifstream file(path, std::ios::binary);
		return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	}

	bool PowerOfTwo(size_t n) { return n >= 0x8000 && !(n & (n - 1)); }
}

// ---- the display ----

bool WhitestarDisplay::Load(const std::string& path)
{
	Rom = ReadFile(path);
	if (!PowerOfTwo(Rom.size()))
		Rom.clear();
	return !Rom.empty();
}

void WhitestarDisplay::PowerOn()
{
	Bank = Register = Page = Latch = State = 0;
	Busy = false;
	IrqLine = FirqLine = false;
	Ahead = 0;
	FrameIn = FrameEvery;
	Reset();
}

void WhitestarDisplay::Command(uint8_t value)
{
	Latch = value;
	Busy = true;
	IrqLine = true;
}

void WhitestarDisplay::Run(int cycles)
{
	Ahead -= cycles;
	while (Ahead < 0)
	{
		int c = Step();
		Ahead += c;
		if ((FrameIn -= c) > 0)
			continue;
		FrameIn += FrameEvery;
		FirqLine = true;
		// two planes, 0x200 apart; the first counts double
		auto first = Picture + (Page & 3) * 0x400, second = first + 0x200;
		for (int k = 0; k < 128 * 32; k++)
		{
			int bit = 7 - (k & 7);
			Shades[k] = static_cast<uint8_t>((first[k >> 3] >> bit & 1) * 2 + (second[k >> 3] >> bit & 1));
		}
	}
}

uint8_t WhitestarDisplay::Read(uint16_t a)
{
	if (a >= 0x8000)
		return Rom[Rom.size() - 0x10000 + a];
	if (a >= 0x4000)
		return Rom[((Bank & 0x1F) * 0x4000 + a - 0x4000) & (Rom.size() - 1)];
	if (a < 0x2000)
		return Ram[a];
	if (a < 0x3000)
		return Picture[a - 0x2000];
	if (a == 0x3000)
		FirqLine = false;
	if (a == 0x3003)
	{
		IrqLine = Busy = false;
		return Latch;
	}
	return 0;
}

void WhitestarDisplay::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
		Ram[a] = v;
	else if (a < 0x3000)
		Picture[a - 0x2000] = v;
	else if (a == 0x3000)
		Register = v;
	else if (a == 0x3001 && Register == 12) // the high half of the picture's start address
		Page = v;
	else if (a == 0x3002)
		Bank = v;
	else if (a == 0x4000)
		State = v;
}

// ---- the sound chip ----

void Bsmt2000::Reset()
{
	std::memset(Registers, 0, sizeof Registers);
	std::memset(At, 0, sizeof At);
	PackedAt = 0;
	PackedStep = 0;
	Predicted = 0;
	Delta = 10;
}

void Bsmt2000::Write(uint8_t reg, uint16_t value)
{
	reg &= 0x7F;
	Registers[reg] = value;
	if (reg < 12)
		At[reg] = static_cast<uint32_t>(value) << 11;
	else if (reg == 0x75) // where the packed voice starts
	{
		PackedAt = value;
		PackedStep = 0;
		Predicted = 0;
		Delta = 10;
	}
}

float Bsmt2000::Sample(const std::vector<uint8_t>& rom)
{
	// mode 5: a voice's registers lie 12 apart: position, rate, loop's end, loop's start, bank, right and left loudness
	enum { RateAt = 0x18, EndAt = 0x24, StartAt = 0x30, BankAt = 0x3C, RightAt = 0x54, LeftAt = 0x60 };
	double sum = 0;
	for (int v = 0; v < 12; v++)
	{
		uint32_t bank = static_cast<uint32_t>(Registers[BankAt + v]) << 16, where = bank + (At[v] >> 11);
		if (where < rom.size())
			sum += static_cast<int8_t>(rom[where]) * 256.0 * (Registers[RightAt + v] + Registers[LeftAt + v]);
		At[v] += Registers[RateAt + v];
		uint32_t end = static_cast<uint32_t>(Registers[EndAt + v]) << 11;
		if (At[v] >= end)
			At[v] += (static_cast<uint32_t>(Registers[StartAt + v]) << 11) - end;
	}
	// the packed voice, 4 bits a sample at a third of the rate
	uint32_t end = Registers[0x6D];
	if (PackedAt < end && Registers[0x73])
	{
		if (PackedStep == 0 || PackedStep == 3)
		{
			uint32_t where = (static_cast<uint32_t>(Registers[0x6F]) << 16) + PackedAt;
			int two = where < rom.size() ? rom[where] : 0;
			int value = PackedStep == 0 ? two >> 4 : two & 15;
			if (value > 7)
				value -= 16;
			int move = Delta * value + (value > 0 ? Delta >> 1 : -(Delta >> 1));
			Predicted = std::max(-32768, std::min(32767, Predicted + move));
			static const int grow[] = {58, 58, 58, 58, 77, 102, 128, 154, 154};
			Delta = std::max(127, std::min(0x6000, Delta * grow[std::abs(value)] >> 6));
		}
		if (++PackedStep == 6)
		{
			PackedStep = 0;
			PackedAt++;
		}
		sum += static_cast<double>(Predicted) * (Registers[0x74] + Registers[0x78]);
	}
	return static_cast<float>(sum / (32768.0 * 65536.0));
}

// ---- the sound board ----

bool WhitestarSound::Load(const std::vector<std::string>& paths)
{
	Rom.clear();
	Samples.clear();
	for (size_t k = 0; k < paths.size(); k++)
	{
		auto data = ReadFile(paths[k]);
		if (data.empty())
			return false;
		if (k == 0)
			Rom = data;
		else
		{
			data.resize(0x100000, 0); // each chip has its megabyte
			Samples.insert(Samples.end(), data.begin(), data.end());
		}
	}
	return Rom.size() == 0x10000 && !Samples.empty();
}

void WhitestarSound::PowerOn()
{
	if (Rom.empty())
		return;
	Chip.Reset();
	Latch = 0xFF;
	High = 0;
	IrqLine = FirqLine = false;
	Ahead = 0;
	FirqIn = SoundFirq;
	Reset();
}

void WhitestarSound::Run(int cycles)
{
	if (Rom.empty())
		return;
	Ahead -= cycles;
	while (Ahead < 0)
	{
		int c = Step();
		Ahead += c;
		if ((FirqIn -= c) <= 0)
		{
			FirqIn += SoundFirq;
			FirqLine = true;
		}
		if ((ChipIn -= c) <= 0)
		{
			ChipIn += static_cast<double>(Hertz) / Bsmt2000::Rate;
			Level = Chip.Sample(Samples);
		}
		if ((OutIn -= c) <= 0)
		{
			OutIn += OutStep;
			Smooth += (Level - Smooth) * 0.6f; // the board's filter takes off the chip's steps (APPROXIMATION)
			Out.push_back(std::tanh(Smooth * 3.2f)); // the amplifier: about as loud as the WPC boards here (APPROXIMATION)
		}
	}
}

uint8_t WhitestarSound::Read(uint16_t a)
{
	if (a < 0x2000)
		return Ram[a];
	if (a >= 0x4000)
	{
		if (a == 0xFFF6) // the clock's interrupt is taken: that is all it waits for
			FirqLine = false;
		return Rom[a];
	}
	switch (a & 0xF00E)
	{
	case 0x2002: return Latch;
	case 0x2006: return 0x80; // the chip is always ready
	default: return 0;
	}
}

void WhitestarSound::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
		Ram[a] = v;
	else if (a == 0x2000)
	{
		if (v & 0x80)
			Chip.Reset();
	}
	else if (a == 0x6000)
		High = v;
	else if (a >= 0xA000 && a < 0xA100) // the register's number stands reversed in the address
		Chip.Write(static_cast<uint8_t>(~a & 0xFF), static_cast<uint16_t>(High << 8 | v));
}

// ---- the game's board ----

bool WhitestarBoard::Load(const std::string& cpu, const std::string& display)
{
	Rom = ReadFile(cpu);
	if (!PowerOfTwo(Rom.size()))
		Rom.clear();
	return !Rom.empty() && Display.Load(display);
}

void WhitestarBoard::PowerOn()
{
	Clock = 0;
	Owed = 0;
	Bank = 0;
	FirqIn = GameFirq;
	LampIn = LampEvery;
	Pulses.clear();
	IrqLine = FirqLine = false;
	std::fill(std::begin(CoilOn), std::end(CoilOn), false);
	std::fill(std::begin(CoilFired), std::end(CoilFired), false);
	std::fill(std::begin(CoilTime), std::end(CoilTime), 0);
	std::memset(LampSum, 0, sizeof LampSum);
	Display.PowerOn();
	Speaker.PowerOn();
	Reset();
}

void WhitestarBoard::Run(double seconds)
{
	Owed += seconds * Hertz;
	while (Owed > 0)
	{
		int spent = 0;
		while (spent < 50)
			spent += Step();
		Owed -= spent;
		Clock += spent;
		Display.Run(spent);
		if (!Quiet)
			Speaker.Run(spent);
		if ((FirqIn -= spent) <= 0)
		{
			FirqIn += GameFirq;
			FirqLine = true;
		}
		for (int c = 0; c < 10; c++)
			if (LampColumns >> c & 1)
				for (int r = 0; r < 8; r++)
					if (LampRows >> r & 1)
						LampSum[c][r] += spent;
		if ((LampIn -= spent) <= 0)
		{
			for (int c = 0; c < 10; c++)
				for (int r = 0; r < 8; r++)
				{
					LampLevel[c][r] = std::min(1.0f, static_cast<float>(LampSum[c][r] * 10 / LampEvery));
					LampSum[c][r] = 0;
				}
			LampIn += LampEvery;
		}
		for (size_t k = 0; k < Pulses.size();)
			if (Clock >= Pulses[k].Until)
			{
				Switch(Pulses[k].Switch, false);
				Pulses.erase(Pulses.begin() + k);
			}
			else
				k++;
	}
}

void WhitestarBoard::Coils(int first, uint8_t value)
{
	for (int k = 0; k < 8; k++)
	{
		bool on = value >> k & 1;
		int number = first + k;
		if (on && !CoilOn[number] && Clock - CoilTime[number] > CoilHold)
			CoilFired[number] = true;
		if (on || CoilOn[number])
			CoilTime[number] = Clock;
		CoilOn[number] = on;
	}
}

bool WhitestarBoard::Coil(int number) const
{
	return CoilOn[number] || (CoilTime[number] && Clock - CoilTime[number] < CoilHold);
}

bool WhitestarBoard::TakeCoil(int number)
{
	bool fired = CoilFired[number];
	CoilFired[number] = false;
	return fired;
}

void WhitestarBoard::Switch(int number, bool closed)
{
	auto& column = Matrix[(number - 1) / 8];
	int bit = 1 << ((number - 1) % 8);
	column = static_cast<uint8_t>(closed ? column | bit : column & ~bit);
}

void WhitestarBoard::Pulse(int number, double seconds)
{
	Switch(number, true);
	auto until = Clock + static_cast<uint64_t>(seconds * Hertz);
	for (auto& pulse : Pulses)
		if (pulse.Switch == number)
		{
			pulse.Until = until;
			return;
		}
	Pulses.push_back({number, until});
}

void WhitestarBoard::Dedicated(int bit, bool closed)
{
	Door = static_cast<uint8_t>(closed ? Door | 1 << bit : Door & ~(1 << bit));
}

void WhitestarBoard::LoadRam(const std::vector<uint8_t>& ram)
{
	if (ram.size() == sizeof Ram)
		std::copy(ram.begin(), ram.end(), Ram);
}

uint8_t WhitestarBoard::Read(uint16_t a)
{
	if (a >= 0x8000)
	{
		if (a == 0xFFF6) // the clock's interrupt is taken: that is all it waits for
			FirqLine = false;
		return Rom[Rom.size() - 0x10000 + a];
	}
	if (a >= 0x4000)
		return Rom[((Bank & 0x1F) * 0x4000 + a - 0x4000) & (Rom.size() - 1)];
	if (a < 0x2000)
		return Ram[a];
	switch (a)
	{
	case 0x3000: return static_cast<uint8_t>(~Door);
	case 0x3100: return 0xFF; // the country switches: all off, the USA
	case 0x3400:
	{
		uint8_t rows = 0;
		for (int c = 0; c < 8; c++)
			if (SwitchColumn >> c & 1)
				rows |= Matrix[c];
		return static_cast<uint8_t>(~rows);
	}
	case 0x3700: return Display.Status();
	default: return 0;
	}
}

void WhitestarBoard::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
	{
		Ram[a] = v;
		return;
	}
	switch (a)
	{
	case 0x2000: Coils(9, v); break;
	case 0x2001: Coils(1, v); break;
	case 0x2002: Coils(17, v); break;
	case 0x2003: Coils(25, v); break;
	case 0x2008: LampColumns = static_cast<uint16_t>((LampColumns & 0x300) | v); break;
	case 0x2009: LampColumns = static_cast<uint16_t>((LampColumns & 0xFF) | (v & 3) << 8); break;
	case 0x200A: LampRows = v; break;
	case 0x3200: Bank = v; break;
	case 0x3300: SwitchColumn = v; break;
	case 0x3600: Display.Command(v); break;
	case 0x3601: Display.PowerOn(); break;
	case 0x3800: Speaker.Command(v); break;
	default: break;
	}
}
