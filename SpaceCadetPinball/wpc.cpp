#include "pch.h"
#include "wpc.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>

namespace
{
	constexpr int Hertz = 2000000;
	constexpr int IrqEvery = 2048;             // 976 a second
	constexpr int RowEvery = Hertz / 122 / 32; // the display's rows
	constexpr int CrossEvery = Hertz / 120;    // the mains' zero crossings
	constexpr int LampEvery = 64000;           // two rounds of the lamp matrix
	constexpr int CoilHold = Hertz / 25;       // a coil that is pulsed quickly counts as held

	enum Ports : uint16_t
	{
		FlipperPort = 0x3FD4, SoundData = 0x3FDC, SoundControl = 0x3FDD,
		DmdHigh = 0x3FBC, DmdLine = 0x3FBD, DmdLow = 0x3FBE, DmdShown = 0x3FBF,
		Coils25 = 0x3FE0, Coils1 = 0x3FE1, Coils17 = 0x3FE2, Coils9 = 0x3FE3,
		LampRows = 0x3FE4, LampColumns = 0x3FE5, TriacPort = 0x3FE6, Jumpers = 0x3FE7, DoorPort = 0x3FE8,
		SwitchRows = 0x3FE9, SwitchColumns = 0x3FEA, Coils37 = 0x3FEB, // the last on an extra board (Twilight Zone)
		// WPC-95
		Dmd3200 = 0x3FB8, Dmd3000 = 0x3FB9, Dmd3600 = 0x3FBA, Dmd3400 = 0x3FBB, FlipperCoil95 = 0x3FEE, FlipperSwitch95 = 0x3FEF,
		ShiftHigh = 0x3FF4, ShiftLow = 0x3FF5, ShiftBit = 0x3FF6, ShiftBit2 = 0x3FF7, FirqSource = 0x3FF8,
		ClockHours = 0x3FFA, ClockMinutes = 0x3FFB, BankPort = 0x3FFC, LockPort = 0x3FFD, LockSize = 0x3FFE, CrossPort = 0x3FFF,
	};
	constexpr uint16_t FirstPort = 0x3FB0;
}

bool WpcBoard::Load(const std::string& romPath)
{
	std::ifstream file(romPath, std::ios::binary);
	Rom.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	auto size = Rom.size();
	if (size != 0x20000 && size != 0x40000 && size != 0x80000 && size != 0x100000)
		Rom.clear();
	return !Rom.empty();
}

// The security chip (a PIC) of a machine with the serial number GAME 123456 12345 123. The program works out the check
// digits of what it is told and compares them; the sums are the chip's, as PinMAME describes them.
void WpcBoard::Make95(int game)
{
	Is95 = true;
	int n[20] = {};
	const int tail[] = {1, 2, 3, 4, 5, 6, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3}; // the gaps are not used
	n[0] = game / 100 % 10;
	n[1] = game / 10 % 10;
	n[2] = game % 10;
	for (int k = 4; k < 20; k++)
		n[k] = tail[k - 4];
	auto& s = Secret;
	auto put = [&s](uint32_t v, std::initializer_list<int> places) // the last place has the lowest byte
	{
		int shift = 8 * (static_cast<int>(places.size()) - 1);
		for (int p : places)
		{
			s[p] = static_cast<uint8_t>(v >> shift);
			shift -= 8;
		}
	};
	s[10] = 0x12;
	s[2] = 0x34;
	put((n[5] + 10 * n[8] + 100 * n[1] + s[10] * 5u) * 0x1BCD + 0x1F3F0, {1, 11, 9});
	put((n[7] + 10 * n[9] + 100 * n[0] + 1000 * n[18] + 10000 * n[2] + 2u * s[10] + s[2]) * 0x107F + 0x71E259, {7, 12, 0, 8});
	put((n[17] + 10 * n[6] + 100 * n[4] + 1000 * n[19] + static_cast<uint32_t>(s[2])) * 0x245 + 0x3D74, {3, 14, 6});
	put(99999 - (n[11] + 10 * n[12] + 100 * n[13] + 1000 * n[14] + 10000 * n[15]), {15, 4});
}

void WpcBoard::WriteChip(uint8_t v)
{
	if (CodeLeft > 0) // three bytes that unlock the switches; not checked here
		CodeLeft--;
	else if (v == 0)
	{
		Mix = 0xA5;
		Secret[5] = Secret[0] ^ Secret[15];
		Secret[13] = Secret[2] ^ Secret[12];
		ChipCount = 0x20;
	}
	else if (v == 0x20)
		CodeLeft = 3;
	else if (v == 0x0D)
		ChipCount = (ChipCount - 1) & 0x1F;
	ChipAsked = v;
}

uint8_t WpcBoard::ReadChip()
{
	if (ChipAsked == 0x0D)
		return ChipCount;
	if (ChipAsked >= 0x16 && ChipAsked <= 0x1D) // the switch columns
		return Matrix[ChipAsked - 0x15] ^ Inverted[ChipAsked - 0x15];
	if ((ChipAsked & 0xF0) != 0x70)
		return 0;
	auto value = Secret[ChipAsked & 15];
	Mix = static_cast<uint8_t>(Mix >> 4 | ChipAsked << 4);
	Secret[5] = static_cast<uint8_t>((Secret[5] ^ Mix) + Secret[13]);
	Secret[13] = static_cast<uint8_t>((Secret[13] + Mix) ^ Secret[5]);
	return value;
}

void WpcBoard::PowerOn()
{
	Clock = 0;
	Bank = 0;
	Owed = 0;
	IrqIn = IrqEvery;
	RowIn = RowEvery;
	LampIn = LampEvery;
	CrossIn = CrossEvery;
	FirqDmd = FirqTimer = Crossed = false;
	Pulses.clear();
	Reset();
}

void WpcBoard::Run(double seconds)
{
	Owed += seconds * Hertz;
	while (Owed > 0)
	{
		int cycles = Step();
		Tick(cycles);
		Owed -= cycles;
	}
}

void WpcBoard::Tick(int cycles)
{
	Clock += cycles;
	if ((IrqIn -= cycles) <= 0)
	{
		IrqIn += IrqEvery;
		IrqLine = true;
		for (size_t k = 0; k < Pulses.size();)
		{
			if (Pulses[k].Until > Clock)
			{
				k++;
				continue;
			}
			Switch(Pulses[k].Switch, false);
			Pulses.erase(Pulses.begin() + k);
		}
	}
	if ((RowIn -= cycles) <= 0)
	{
		RowIn += RowEvery;
		if (++Row == 32)
		{
			Row = 0;
			std::memcpy(FrameBits[FrameAt], Dmd[Port[DmdShown - FirstPort] & 15], 512);
			FrameAt = (FrameAt + 1) % 3;
			if (!FrameAt)
				ShadeDots();
		}
		if (Row == Port[DmdLine - FirstPort]) // FF: none
			FirqDmd = FirqLine = true;
	}
	for (int c = 0; c < 8; c++)
		if (LampColumn >> c & 1)
			for (int r = 0; r < 8; r++)
				if (LampRow >> r & 1)
					LampSum[c][r] += cycles;
	if ((LampIn -= cycles) <= 0)
	{
		LampIn += LampEvery;
		for (int c = 0; c < 8; c++)
			for (int r = 0; r < 8; r++)
			{
				LampLevel[c][r] = static_cast<float>(std::min(1.0, LampSum[c][r] / LampEvery * 8));
				LampSum[c][r] = 0;
			}
	}
	for (int g = 0; g < 5; g++) // a triac once lit stays so until the current crosses zero
		if (GiCount[g] || Triac >> g & 1)
			GiCount[g] += cycles;
	if ((CrossIn -= cycles) <= 0)
	{
		CrossIn += CrossEvery;
		Crossed = true;
		for (int g = 0; g < 5; g++)
		{
			GiLevel[g] = std::min(8, (GiCount[g] * 8 + CrossEvery / 2) / CrossEvery);
			GiCount[g] = 0;
		}
	}
	SoundRun(cycles);
}

void WpcBoard::ShadeDots()
{
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 128; x++)
		{
			int sum = 0;
			for (int f = 0; f < 3; f++)
				sum += FrameBits[f][y * 16 + x / 8] >> (x & 7) & 1;
			Shades[y * 128 + x] = static_cast<uint8_t>(sum);
		}
}

void WpcBoard::Coils(int first, uint8_t value, int count)
{
	for (int k = 0; k < count; k++)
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

bool WpcBoard::Coil(int number) const
{
	return CoilOn[number] || (CoilTime[number] && Clock - CoilTime[number] < CoilHold);
}

bool WpcBoard::TakeCoil(int number)
{
	bool fired = CoilFired[number];
	CoilFired[number] = false;
	return fired;
}

float WpcBoard::Lamp(int number) const
{
	return LampLevel[number / 10 - 1][number % 10 - 1];
}

int WpcBoard::Illumination(int string) const
{
	return GiLevel[string];
}

void WpcBoard::Switch(int number, bool closed)
{
	int column = number / 10, bit = number % 10 - 1;
	if (closed)
		Matrix[column] |= 1 << bit;
	else
		Matrix[column] &= ~(1 << bit);
}

bool WpcBoard::SwitchState(int number) const
{
	return Matrix[number / 10] >> (number % 10 - 1) & 1;
}

void WpcBoard::Pulse(int number, double seconds)
{
	Switch(number, true);
	for (auto& pulse : Pulses)
		if (pulse.Switch == number)
		{
			pulse.Until = Clock + static_cast<uint64_t>(seconds * Hertz);
			return;
		}
	Pulses.push_back({number, Clock + static_cast<uint64_t>(seconds * Hertz)});
}

void WpcBoard::SetOpto(int number)
{
	Inverted[number / 10] |= 1 << (number % 10 - 1);
}

void WpcBoard::Cabinet(int bit, bool closed)
{
	Door = closed ? Door | 1 << bit : Door & ~(1 << bit);
}

void WpcBoard::FlipperButton(int bit, bool closed)
{
	FlipperInput = closed ? FlipperInput | 1 << bit : FlipperInput & ~(1 << bit);
}

uint8_t WpcBoard::Read(uint16_t a)
{
	if (a < 0x3000)
		return Ram[a & 0x1FFF];
	if (a >= 0x8000)
		return Rom[Rom.size() - 0x10000 + a];
	if (a >= 0x4000)
		return Rom[(static_cast<size_t>(Bank) * 0x4000 + a - 0x4000) & (Rom.size() - 1)];
	if (Is95 && a >= 0x3000 && a < 0x3800)
	{
		const uint16_t pages[] = {Dmd3000, Dmd3200, Dmd3400, Dmd3600};
		return Dmd[Port[pages[(a - 0x3000) >> 9] - FirstPort] & 15][a & 0x1FF];
	}
	if (a >= 0x3800 && a < 0x3C00)
		return Dmd[Port[(a < 0x3A00 ? DmdLow : DmdHigh) - FirstPort] & 15][a & 0x1FF];
	return a >= FirstPort ? ReadPort(a) : 0;
}

void WpcBoard::Write(uint16_t a, uint8_t v)
{
	if (a < 0x3000)
	{
		// the settings at the top of the memory can only be written while it is unlocked
		int size = Port[LockSize - FirstPort], locked = 0x1000; // 0: 4 KB, 1: 2 KB, 3: 1 KB ...
		for (int k = 0; k < 4; k++)
			locked |= (size >> k & 1) << (11 - k);
		if (Port[LockPort - FirstPort] == 0xB4 || (a & locked) != locked)
			Ram[a & 0x1FFF] = v;
	}
	else if (Is95 && a < 0x3800)
	{
		const uint16_t pages[] = {Dmd3000, Dmd3200, Dmd3400, Dmd3600};
		Dmd[Port[pages[(a - 0x3000) >> 9] - FirstPort] & 15][a & 0x1FF] = v;
	}
	else if (a >= 0x3800 && a < 0x3C00)
		Dmd[Port[(a < 0x3A00 ? DmdLow : DmdHigh) - FirstPort] & 15][a & 0x1FF] = v;
	else if (a >= FirstPort && a < 0x4000)
		WritePort(a, v);
}

uint8_t WpcBoard::ReadPort(uint16_t a)
{
	auto stored = Port[a - FirstPort];
	switch (a)
	{
	case FlipperPort: return ~FlipperInput;
	case FlipperSwitch95: return Is95 ? ~FlipperInput : stored;
	case SoundData: return SoundRead(0);
	case SoundControl: return SoundRead(1);
	case Jumpers: return 0;
	case DoorPort: return Door;
	case SwitchRows:
	{
		if (Is95)
			return ReadChip();
		uint8_t rows = 0;
		for (int c = 0; c < 8; c++)
			if (Port[SwitchColumns - FirstPort] >> c & 1)
				rows |= Matrix[c + 1] ^ Inverted[c + 1];
		if (Port[Coils37 - FirstPort] & 0x80) // Twilight Zone's clock: coil 44 lets its light beams be read
			rows |= Matrix[9] ^ Inverted[9];
		return rows;
	}
	case ShiftHigh:
		return stored + ((Port[ShiftLow - FirstPort] + (Port[ShiftBit - FirstPort] >> 3)) >> 8);
	case ShiftLow: return stored + (Port[ShiftBit - FirstPort] >> 3);
	case ShiftBit:
	case ShiftBit2: return 1 << (stored & 7);
	case FirqSource: return FirqDmd ? 0x00 : 0x80;
	case ClockHours:
	case ClockMinutes:
	{
		auto now = std::time(nullptr);
		auto local = std::localtime(&now);
		return static_cast<uint8_t>(local ? a == ClockHours ? local->tm_hour : local->tm_min : 0);
	}
	case CrossPort:
	{
		uint8_t v = Crossed ? 0x80 : 0;
		Crossed = false;
		return v;
	}
	default: return stored;
	}
}

void WpcBoard::WritePort(uint16_t a, uint8_t v)
{
	Port[a - FirstPort] = v;
	switch (a)
	{
	case FlipperPort: Flippers = ~v; break;
	case FlipperCoil95:
		if (Is95)
		{
			Flippers = v;
			Coils(33, v >> 4, 4); // machines without upper flippers have other things there
		}
		break;
	case SwitchColumns:
		if (Is95)
			WriteChip(v);
		break;
	case SoundData: SoundWrite(0, v); break;
	case SoundControl: SoundWrite(1, v); break;
	case Coils1: Coils(1, v); break;
	case Coils9: Coils(9, v); break;
	case Coils17: Coils(17, v); break;
	case Coils25:
		Coils(25, v);
		if (Is95)
			Coils(37, v >> 4, 4); // 29..32 are PinMAME's 37..40, as are the tables' scripts
		break;
	case Coils37:
		if (!Is95)
			Coils(37, v);
		break;
	case LampRows: LampRow = v; break;
	case LampColumns: LampColumn = v; break;
	case TriacPort: Triac = v; break;
	case BankPort: Bank = v; break;
	case DmdLine:
		FirqDmd = false;
		FirqLine = FirqTimer;
		break;
	case FirqSource:
		FirqTimer = false;
		FirqLine = FirqDmd;
		break;
	case CrossPort:
		if (v & 0x80)
			IrqLine = false;
		break;
	default: break;
	}
}

std::vector<uint8_t> WpcBoard::SaveRam() const
{
	return std::vector<uint8_t>(Ram, Ram + sizeof Ram);
}

void WpcBoard::LoadRam(const std::vector<uint8_t>& ram)
{
	if (ram.size() == sizeof Ram)
		std::copy(ram.begin(), ram.end(), Ram);
}
