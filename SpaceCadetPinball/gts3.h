#pragma once

#include "m65c02.h"
#include "gts3_sound.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Gottlieb's System 3 boards (1989-96), dot matrix generation: a 65C02 with two 6522s for the game, a 65C02 with a 6845
// for the display, and a sound board. Each runs its own program from the ROM files the user supplies. What the addresses
// and lines mean follows PinMAME's System 3 driver (src/wpc/gts3.c), checked against Cue Ball Wizard's programs.

// The 6522 Versatile Interface Adapter, stepped one clock at a time: ports, both timers, the shift register, CA1/CA2 and
// CB1/CB2, the interrupt flags. After the data sheet and MAME's timing accurate core (as in PinMAME's 6522via.c).
class Via6522
{
public:
	std::function<uint8_t()> InA, InB;
	std::function<void(uint8_t)> OutB;
	std::function<void(bool)> OutCa2, OutCb2;
	bool Irq() const { return Ifr & 0x80; }

	void Reset();
	uint8_t Read(int reg);
	void Write(int reg, uint8_t value);
	void Tick(int cycles);
	void SetCa1(bool level);

private:
	enum : uint8_t { CA2 = 1, CA1 = 2, SR = 4, CB2 = 8, CB1 = 16, T2 = 32, T1 = 64 };
	uint8_t Ora = 0, Orb = 0, DdrA = 0, DdrB = 0, Acr = 0, Pcr = 0, Ifr = 0, Ier = 0, Sr = 0;
	uint16_t T1Counter = 0xFFFF, T1Latch = 0xFFFF, T2Counter = 0xFFFF;
	uint8_t T2LatchLow = 0xFF;
	bool T1Armed = false, T1Reload = false, T2Armed = false, Pb7 = true;
	bool Ca1In = false, Ca2Out = true, Cb2Out = true, Cb1Out = true;
	int ShiftCount = 0, ShiftIn = 0, Ca2PulseIn = 0, Cb2PulseIn = 0;
	bool ShiftDone = true;

	void Flag(uint8_t bits, bool on);
	void SetCa2(bool level);
	void SetCb2(bool level);
	uint8_t PortB() const;
	int ShiftMode() const { return (Acr >> 2) & 7; }
	void ShiftClock();
};

class Gts3Display : public M65C02
{
public:
	static constexpr double Hertz = 3579545.0 / 2;
	bool Load(const std::string& path);
	void PowerOn();
	void Run(int cycles);
	void Command(uint8_t value) { Latch = value; IrqLine = true; }
	void ResetCpu() { IrqLine = false; Reset(); }
	bool Status1() const { return Port & 0x20; }
	bool Status2() const { return Port & 0x40; }
	const uint8_t* Dots() const { return Shades; } // 128 x 32: 0..3

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	void Frame();
	std::vector<uint8_t> Rom;
	uint8_t Ram[0x2000] = {}, Crtc[18] = {}, CrtcIndex = 0, Latch = 0, Port = 0;
	uint8_t Frames[12][512] = {}, Shades[128 * 32] = {};
	int FrameAt = 0, VsyncIn = 0;
	int VsyncPeriod() const;
};

class Gts3Board : public M65C02
{
public:
	static constexpr double Hertz = 2000000;
	bool Load(const std::string& cpu, const std::string& display, const std::vector<std::string>& sound = {});
	void PowerOn();
	void Run(double seconds);
	Gts3Sound Speaker; // the sound board, if its ROMs were there

	// switches: the manual's numbers, column * 10 + row (0..117); -8 test, -7 tilt, -6 slam
	void Switch(int number, bool closed);
	void Pulse(int number, double seconds = 0.04);
	bool SwitchState(int number) const;
	bool Coil(int number) const;                // 1..32; on, or was within the last moments
	bool CoilNow(int number) const { return number >= 1 && number <= 32 && (Solenoids >> (number - 1) & 1); }
	bool TakeCoil(int number);                  // true once for every time it was switched on
	float Lamp(int number) const;               // column * 10 + row: 0..1
	const uint8_t* Dots() const { return Display.Dots(); }
	uint8_t SoundCommand() const { return SoundData; }
	bool GameOn() const { return Solenoids >> 31 & 1; } // relay Q: the flippers have power

	uint8_t Peek(uint16_t address) const { return Ram[address & 0x1FFF]; }
	std::vector<uint8_t> SaveRam() const { return std::vector<uint8_t>(Ram, Ram + sizeof Ram); }
	void LoadRam(const std::vector<uint8_t>& ram);

	std::function<void(uint8_t)> OnSound; // a command for the sound board
	bool Quiet = false;
	uint64_t Clock = 0; // cycles since power on

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	Via6522 U4, U5;
	Gts3Display Display;
	std::vector<uint8_t> Rom;
	uint8_t Ram[0x2000] = {}, Matrix[12] = {}, LampRow = 0, U4PortB = 0, SoundData = 0;
	bool Test = false, Tilt = false, Slam = false, Strobe = false;
	uint16_t LampColumn = 0;
	uint32_t Solenoids = 0;
	double Owed = 0, DisplayOwed = 0;
	int LampIn = 0;
	struct Timed { int Switch; uint64_t Until; };
	std::vector<Timed> Pulses;
	bool CoilFired[33] = {};
	uint64_t CoilTime[33] = {};
	double LampSum[12][8] = {};
	float LampLevel[12][8] = {};

	void SetSolenoids(int byte, uint8_t value);
	void Lamps(int spent);
};
