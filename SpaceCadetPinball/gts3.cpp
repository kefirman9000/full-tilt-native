#include "pch.h"
#include "gts3.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace
{
	constexpr int LampEvery = 64000;                  // cycles over which a lamp's light is averaged
	constexpr int CoilHold = static_cast<int>(Gts3Board::Hertz / 25); // a coil that is pulsed quickly counts as held

	std::vector<uint8_t> ReadFile(const std::string& path)
	{
		std::ifstream file(path, std::ios::binary);
		return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	}

	bool PowerOfTwo(size_t n) { return n >= 0x8000 && !(n & (n - 1)); }
}

// ---- the 6522 ----

void Via6522::Reset()
{
	Ora = Orb = DdrA = DdrB = Acr = Pcr = Ifr = Ier = Sr = 0;
	T1Counter = T1Latch = T2Counter = 0xFFFF;
	T2LatchLow = 0xFF;
	T1Armed = T1Reload = T2Armed = false;
	Pb7 = Ca2Out = Cb2Out = Cb1Out = true;
	ShiftCount = ShiftIn = Ca2PulseIn = Cb2PulseIn = 0;
	ShiftDone = true;
}

void Via6522::Flag(uint8_t bits, bool on)
{
	Ifr = on ? Ifr | bits : Ifr & ~bits;
	Ifr = (Ifr & Ier & 0x7F) ? Ifr | 0x80 : Ifr & 0x7F;
}

void Via6522::SetCa2(bool level)
{
	if (level != Ca2Out && OutCa2)
		OutCa2(level);
	Ca2Out = level;
}

void Via6522::SetCb2(bool level)
{
	if (level != Cb2Out && OutCb2)
		OutCb2(level);
	Cb2Out = level;
}

void Via6522::SetCa1(bool level)
{
	if (level == Ca1In)
		return;
	bool rising = level && !Ca1In;
	Ca1In = level;
	if (rising == static_cast<bool>(Pcr & 1)) // PCR bit 0: 1 the rising edge, 0 the falling one
	{
		Flag(CA1, true);
		if ((Pcr & 0x0E) == 0x08) // CA2 handshake output: goes high again on the CA1 edge
			SetCa2(true);
	}
}

uint8_t Via6522::PortB() const
{
	uint8_t in = InB ? InB() : 0xFF;
	uint8_t pb = static_cast<uint8_t>((Orb & DdrB) | (in & ~DdrB));
	if (Acr & 0x80) // T1 drives PB7
		pb = static_cast<uint8_t>((pb & 0x7F) | (Pb7 ? 0x80 : 0));
	return pb;
}

uint8_t Via6522::Read(int reg)
{
	switch (reg & 15)
	{
	case 0:
		Flag(CB1 | ((Pcr & 0xA0) == 0x20 ? 0 : CB2), false);
		return PortB();
	case 1:
		Flag(CA1 | ((Pcr & 0x0A) == 0x02 ? 0 : CA2), false);
		if ((Pcr & 0x0E) == 0x08)
			SetCa2(false);
		else if ((Pcr & 0x0E) == 0x0A)
		{
			SetCa2(false);
			Ca2PulseIn = 1;
		}
		[[fallthrough]];
	case 15:
	{
		uint8_t in = InA ? InA() : 0xFF;
		return static_cast<uint8_t>((Ora & DdrA) | (in & ~DdrA));
	}
	case 2: return DdrB;
	case 3: return DdrA;
	case 4: Flag(T1, false); return T1Counter & 0xFF;
	case 5: return T1Counter >> 8;
	case 6: return T1Latch & 0xFF;
	case 7: return T1Latch >> 8;
	case 8: Flag(T2, false); return T2Counter & 0xFF;
	case 9: return T2Counter >> 8;
	case 10:
		Flag(SR, false);
		if (ShiftMode())
		{
			ShiftCount = 8;
			ShiftDone = false;
		}
		return Sr;
	case 11: return Acr;
	case 12: return Pcr;
	case 13: return Ifr;
	default: return Ier | 0x80;
	}
}

void Via6522::Write(int reg, uint8_t v)
{
	switch (reg & 15)
	{
	case 0:
		Orb = v;
		Flag(CB1 | ((Pcr & 0xA0) == 0x20 ? 0 : CB2), false);
		if (!ShiftMode() && (Pcr & 0xE0) == 0x80)
			SetCb2(false);
		else if (!ShiftMode() && (Pcr & 0xE0) == 0xA0)
		{
			SetCb2(false);
			Cb2PulseIn = 1;
		}
		if (OutB)
			OutB(PortB());
		break;
	case 1:
		Flag(CA1 | ((Pcr & 0x0A) == 0x02 ? 0 : CA2), false);
		if ((Pcr & 0x0E) == 0x08)
			SetCa2(false);
		else if ((Pcr & 0x0E) == 0x0A)
		{
			SetCa2(false);
			Ca2PulseIn = 1;
		}
		[[fallthrough]];
	case 15: Ora = v; break;
	case 2:
		DdrB = v;
		if (OutB)
			OutB(PortB());
		break;
	case 3: DdrA = v; break;
	case 4: case 6: T1Latch = static_cast<uint16_t>((T1Latch & 0xFF00) | v); break;
	case 5:
		T1Latch = static_cast<uint16_t>((T1Latch & 0xFF) | v << 8);
		T1Counter = T1Latch;
		T1Reload = false;
		T1Armed = true;
		Flag(T1, false);
		if (Acr & 0x80)
		{
			Pb7 = false;
			if (OutB)
				OutB(PortB());
		}
		break;
	case 7:
		T1Latch = static_cast<uint16_t>((T1Latch & 0xFF) | v << 8);
		Flag(T1, false);
		break;
	case 8: T2LatchLow = v; break;
	case 9:
		T2Counter = static_cast<uint16_t>(T2LatchLow | v << 8);
		T2Armed = true;
		Flag(T2, false);
		break;
	case 10:
		Sr = v;
		Flag(SR, false);
		if (ShiftMode())
		{
			ShiftCount = 8;
			ShiftDone = false;
		}
		break;
	case 11:
	{
		int was = ShiftMode();
		Acr = v;
		if (ShiftMode() != was)
			ShiftIn = (ShiftMode() == 2 || ShiftMode() == 6) ? 1 : T2LatchLow + 2;
		if (OutB)
			OutB(PortB());
		break;
	}
	case 12:
		Pcr = v;
		if ((Pcr & 0x0E) == 0x0C)
			SetCa2(false);
		else if ((Pcr & 0x0E) == 0x0E)
			SetCa2(true);
		if (!ShiftMode() && (Pcr & 0xE0) == 0xC0)
			SetCb2(false);
		else if (!ShiftMode() && (Pcr & 0xE0) == 0xE0)
			SetCb2(true);
		break;
	case 13: Flag(v & 0x7F, false); break;
	default:
		Ier = (v & 0x80) ? (Ier | (v & 0x7F)) : (Ier & ~(v & 0x7F));
		Flag(0, false);
		break;
	}
}

// one edge of the shift clock (CB1): bits go out on its falling edges, in on its rising ones
void Via6522::ShiftClock()
{
	int mode = ShiftMode();
	if (ShiftDone && mode != 4)
		return;
	Cb1Out = !Cb1Out;
	if (mode >= 4) // out: 4 free running at T2's rate, 5 under T2, 6 at the CPU clock
	{
		if (!Cb1Out)
		{
			bool bit = Sr & 0x80;
			Sr = static_cast<uint8_t>(Sr << 1 | (bit ? 1 : 0));
			ShiftCount = (ShiftCount - 1) & 7;
			SetCb2(bit);
		}
		else if (mode != 4 && ShiftCount == 0)
		{
			ShiftDone = true;
			Flag(SR, true);
		}
	}
	else if (Cb1Out) // in: 1 under T2, 2 at the CPU clock (CB2 is not wired as an input on these boards)
	{
		Sr = static_cast<uint8_t>(Sr << 1);
		ShiftCount = (ShiftCount - 1) & 7;
		if (ShiftCount == 0)
		{
			ShiftDone = true;
			Flag(SR, true);
		}
	}
}

void Via6522::Tick(int cycles)
{
	for (int n = 0; n < cycles; n++)
	{
		// T1: latch .. 0, $FFFF, latch (continuous: N + 2 clocks a period)
		if (T1Reload)
		{
			T1Counter = T1Latch;
			T1Reload = false;
		}
		else if (T1Counter == 0)
		{
			if (T1Armed)
			{
				Flag(T1, true);
				if (Acr & 0x80)
				{
					Pb7 = !Pb7;
					if (OutB)
						OutB(PortB());
				}
				if (!(Acr & 0x40))
					T1Armed = false;
			}
			T1Counter = 0xFFFF;
			if (Acr & 0x40)
				T1Reload = true;
		}
		else
			T1Counter--;

		// T2: one shot (pulse counting on PB6 is not used here)
		int mode = ShiftMode();
		if (!(Acr & 0x20))
		{
			if (T2Counter == 0 && T2Armed)
			{
				T2Armed = false;
				Flag(T2, true);
			}
			T2Counter--;
		}
		// the shift register's clock: T2's low latch + 2 clocks per edge (modes 1, 4, 5), every clock (2, 6)
		if (mode && mode != 3 && mode != 7 && --ShiftIn <= 0)
		{
			ShiftClock();
			ShiftIn = (mode == 2 || mode == 6) ? 1 : T2LatchLow + 2;
		}

		if (Ca2PulseIn && --Ca2PulseIn == 0)
			SetCa2(true);
		if (Cb2PulseIn && --Cb2PulseIn == 0)
			SetCb2(true);
	}
}

// ---- the display: 65C02, 6845, 256 KB of pictures ----

bool Gts3Display::Load(const std::string& path)
{
	Rom = ReadFile(path);
	if (!PowerOfTwo(Rom.size()))
		Rom.clear();
	return !Rom.empty();
}

void Gts3Display::PowerOn()
{
	std::memset(Ram, 0, sizeof Ram);
	std::memset(Crtc, 0, sizeof Crtc);
	CrtcIndex = Latch = Port = 0;
	FrameAt = 0;
	VsyncIn = 0;
	IrqLine = false;
	Reset();
}

int Gts3Display::VsyncPeriod() const
{
	// (horizontal total + 1) * ((vertical total + 1) * (scan lines + 1) + vertical adjust) clocks, as PinMAME's 6845
	int cycles = (Crtc[0] + 1) * ((Crtc[4] + 1) * (Crtc[9] + 1) + Crtc[5]);
	return cycles < Hertz / 1000 ? 0 : cycles; // PinMAME: no vertical sync below a millisecond (not set up yet)
}

void Gts3Display::Run(int cycles)
{
	while (cycles > 0)
	{
		int spent = Step();
		cycles -= spent;
		int period = VsyncPeriod();
		if (!period)
			continue;
		if ((VsyncIn -= spent) <= 0)
		{
			VsyncIn += period;
			if (VsyncIn <= 0)
				VsyncIn = period;
			Frame();
			Nmi();
		}
	}
}

void Gts3Display::Frame()
{
	// the picture: 128 x 32 dots, 16 bytes a row, at 0x1000 + (6845 start address >> 2)
	int start = ((Crtc[12] & 0x3F) << 8 | Crtc[13]) >> 2;
	for (int k = 0; k < 512; k++)
		Frames[FrameAt][k] = Ram[(0x1000 + start + k) & 0x1FFF];
	FrameAt = (FrameAt + 1) % 12;
	// Its shades come from dots lit in some of the frames: PinMAME sums the last 12 for Cue Ball Wizard and gives five
	// levels (0, 1-2, 3-5, 6-11, 12). This engine shows four: APPROXIMATION 0, 1-5, 6-11, 12
	for (int k = 0; k < 512; k++)
		for (int b = 0; b < 8; b++)
		{
			int lit = 0;
			for (auto& frame : Frames)
				lit += frame[k] >> (7 - b) & 1;
			Shades[k * 8 + b] = static_cast<uint8_t>(lit == 0 ? 0 : lit <= 5 ? 1 : lit <= 11 ? 2 : 3);
		}
}

uint8_t Gts3Display::Read(uint16_t a)
{
	if (a >= 0x8000)
	{
		if (a == 0xFFFE) // the latch's interrupt is taken: it is held until then (MAME's HOLD_LINE)
			IrqLine = false;
		return Rom[Rom.size() - 0x8000 + (a - 0x8000)];
	}
	if (a >= 0x4000)
	{
		// the page: PA0-PA3 are A14-A17 of the ROM, Q4 its A18
		uint32_t page = (Port & 0x0F) * 0x4000u + (Port & 0x10 ? 0x40000u : 0);
		return Rom[(page + a - 0x4000) & (Rom.size() - 1)];
	}
	if (a < 0x2000)
		return Ram[a];
	if (a == 0x3000)
		return Latch;
	if (a == 0x2801)
		return CrtcIndex < 18 ? Crtc[CrtcIndex] : 0;
	return 0;
}

void Gts3Display::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
		Ram[a] = v;
	else if (a == 0x2800)
		CrtcIndex = v & 0x1F;
	else if (a == 0x2801)
	{
		if (CrtcIndex < 18)
			Crtc[CrtcIndex] = v;
	}
	else if (a == 0x3800) // the output port: page, status 1 and 2 to the game's board, the LED
		Port = v;
}

// ---- the game's board ----

bool Gts3Board::Load(const std::string& cpu, const std::string& display, const std::vector<std::string>& sound)
{
	Speaker.Load(sound); // without it the table is silent, and plays
	Rom = ReadFile(cpu);
	if (Rom.size() < 0xC000)
		Rom.clear();
	// A fresh battery RAM. The game keeps each setting three times (Cue Ball Wizard: 0680, 0700 and 0780 + n)
	// and at power-on its routine (Cue Ball 6417) keeps any value two copies agree on, and loads the factory
	// default from the ROM where all three differ. An all-zero RAM agrees on 0 everywhere: no coin
	// counts and replay reads 00. On the real board a new RAM holds noise, so the defaults load.
	// APPROXIMATION: the noise is the fixed pattern address / 128, under which copies 128 bytes apart always
	// differ; 0000-03FF (the work RAM, cleared by the ROM itself) stays 0. A saved RAM (LoadRam) replaces it.
	std::memset(Ram, 0, sizeof Ram);
	for (int a = 0x400; a < 0x2000; a++)
		Ram[a] = static_cast<uint8_t>(a >> 7);
	return !Rom.empty() && Display.Load(display);
}

void Gts3Board::PowerOn()
{
	Speaker.PowerOn();
	Clock = 0;
	Owed = DisplayOwed = 0;
	LampIn = LampEvery;
	LampColumn = 0;
	LampRow = U4PortB = 0;
	Solenoids = 0;
	Pulses.clear();
	std::fill(std::begin(CoilFired), std::end(CoilFired), false);
	std::fill(std::begin(CoilTime), std::end(CoilTime), 0);
	std::memset(LampSum, 0, sizeof LampSum);

	U4.Reset();
	U5.Reset();
	// U4: PA the switch rows of the strobed column (closed reads 0); PB3 test, PB4 tilt, PB5 / PB7 the display's status
	U4.InA = [this] {
		uint8_t rows = 0;
		for (int c = 0; c < 12; c++)
			if (LampColumn >> c & 1)
			{
				rows = Matrix[c]; // the lowest strobed column, as PinMAME's core_getSwCol
				break;
			}
		return static_cast<uint8_t>(~rows);
	};
	U4.InB = [this] {
		return static_cast<uint8_t>((Test ? 0x08 : 0) | (Tilt ? 0x10 : 0) | (Display.Status1() ? 0x20 : 0) |
			(Strobe ? 0x40 : 0) | (Display.Status2() ? 0x80 : 0));
	};
	U4.OutB = [this](uint8_t v) {
		if (~U4PortB & v & 0x02) // a rising edge of the lamp strobe: the 12 bit column register shifts, PB0 comes in
			LampColumn = static_cast<uint16_t>(((LampColumn << 1) & 0x0FFE) | (v & 1));
		Strobe = v & 0x40;
		U4PortB = v;
	};
	U4.OutCb2 = [this](bool level) {
		if (!level) // CB2 is the CPU's NMI, inverted: a falling edge
			Nmi();
	};
	U4.SetCa1(Slam);
	// U5: PA the sound's command (inverted), CA2 the board's LED
	U5.InA = [] { return static_cast<uint8_t>(0); };
	U5.InB = [] { return static_cast<uint8_t>(0); };
	U5.OutB = nullptr;

	Display.PowerOn();
	IrqLine = false;
	Reset();
}

void Gts3Board::Run(double seconds)
{
	Owed += seconds * Hertz;
	while (Owed > 0)
	{
		int spent = 0;
		while (spent < 32)
		{
			int s = Step();
			U4.Tick(s);
			U5.Tick(s);
			IrqLine = U4.Irq() || U5.Irq();
			spent += s;
			DisplayOwed += s * (Gts3Display::Hertz / Hertz);
			if (DisplayOwed > 8)
			{
				int d = static_cast<int>(DisplayOwed);
				Display.Run(d);
				DisplayOwed -= d;
			}
		}
		Owed -= spent;
		Clock += spent;
		if (!Quiet)
			Speaker.Run(spent);
		Lamps(spent);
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

void Gts3Board::Lamps(int spent)
{
	for (int c = 0; c < 12; c++)
		if (LampColumn >> c & 1)
			for (int r = 0; r < 8; r++)
				if (LampRow >> r & 1)
					LampSum[c][r] += spent;
	if ((LampIn -= spent) <= 0)
	{
		for (int c = 0; c < 12; c++)
			for (int r = 0; r < 8; r++)
			{
				LampLevel[c][r] = std::min(1.0f, static_cast<float>(LampSum[c][r] * 12 / LampEvery));
				LampSum[c][r] = 0;
			}
		LampIn += LampEvery;
	}
}

float Gts3Board::Lamp(int number) const
{
	int c = number / 10, r = number % 10;
	return c < 12 && r < 8 && number >= 0 ? LampLevel[c][r] : 0.0f;
}

void Gts3Board::SetSolenoids(int byte, uint8_t value)
{
	for (int k = 0; k < 8; k++)
	{
		int number = byte * 8 + k + 1;
		bool on = value >> k & 1, was = Solenoids >> (number - 1) & 1;
		if (on && !was && Clock - CoilTime[number] > static_cast<uint64_t>(CoilHold))
			CoilFired[number] = true;
		if (on || was)
			CoilTime[number] = Clock;
	}
	Solenoids = (Solenoids & ~(0xFFu << byte * 8)) | static_cast<uint32_t>(value) << byte * 8;
}

bool Gts3Board::Coil(int number) const
{
	if (number < 1 || number > 32)
		return false;
	return (Solenoids >> (number - 1) & 1) || (CoilTime[number] && Clock - CoilTime[number] < static_cast<uint64_t>(CoilHold));
}

bool Gts3Board::TakeCoil(int number)
{
	if (number < 1 || number > 32)
		return false;
	bool fired = CoilFired[number];
	CoilFired[number] = false;
	return fired;
}

void Gts3Board::Switch(int number, bool closed)
{
	if (number == -8)
		Test = closed;
	else if (number == -7)
		Tilt = closed;
	else if (number == -6)
	{
		Slam = closed;
		U4.SetCa1(closed);
	}
	else if (number >= 0 && number / 10 < 12 && number % 10 < 8)
	{
		auto& column = Matrix[number / 10];
		int bit = 1 << (number % 10);
		column = static_cast<uint8_t>(closed ? column | bit : column & ~bit);
	}
}

bool Gts3Board::SwitchState(int number) const
{
	if (number == -8) return Test;
	if (number == -7) return Tilt;
	if (number == -6) return Slam;
	return number >= 0 && number / 10 < 12 && number % 10 < 8 && (Matrix[number / 10] >> (number % 10) & 1);
}

void Gts3Board::Pulse(int number, double seconds)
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

void Gts3Board::LoadRam(const std::vector<uint8_t>& ram)
{
	if (ram.size() == sizeof Ram)
		std::copy(ram.begin(), ram.end(), Ram);
}

uint8_t Gts3Board::Read(uint16_t a)
{
	if (a >= 0x4000)
		return Rom[Rom.size() - 0x10000 + a];
	if (a < 0x2000)
		return Ram[a];
	if (a < 0x2010)
		return U4.Read(a & 15);
	if (a < 0x2020)
		return U5.Read(a & 15);
	if (a >= 0x2050 && a <= 0x2057) // the printer's adapter: none (PinMAME's status without one)
		return a == 0x2051 ? 0x40 : 0;
	return 0;
}

void Gts3Board::Write(uint16_t a, uint8_t v)
{
	if (a < 0x2000)
		Ram[a] = v;
	else if (a < 0x2010)
		U4.Write(a & 15, v);
	else if (a < 0x2020)
	{
		U5.Write(a & 15, v);
		if ((a & 15) == 1 || (a & 15) == 15) // PA: the sound's command, inverted
		{
			SoundData = static_cast<uint8_t>(~v);
			Speaker.Command(SoundData);
			if (OnSound)
				OnSound(SoundData);
		}
	}
	else if (a == 0x2020) // DS0: the display's latch takes the byte and interrupts its CPU
		Display.Command(v);
	else if (a == 0x2021) // DS1: resets the display's CPU
		Display.ResetCpu();
	else if (a >= 0x2030 && a <= 0x2033)
		SetSolenoids(a - 0x2030, v);
	else if (a == 0x2040)
		LampRow = v;
}
