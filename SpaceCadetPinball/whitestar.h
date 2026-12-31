#pragma once

#include "m6809.h"

#include <cstdint>
#include <string>
#include <vector>

// The Sega / Stern "Whitestar" boards (1995-2004): a 6809 for the game, one with a 6845 for the dot matrix display, and
// one with a BSMT2000 for the sound. Each runs its own program from the ROM files the user supplies. What the addresses
// mean was read off those programs (The Simpsons Pinball Party) and checked against them.

class WhitestarDisplay : public M6809
{
public:
	bool Load(const std::string& path);
	void PowerOn();
	void Run(int cycles);
	void Command(uint8_t value);
	uint8_t Status() const { return static_cast<uint8_t>((Busy ? 0x80 : 0) | (State & 0x0F) << 3); }
	const uint8_t* Dots() const { return Shades; } // 128 x 32: 0..3

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	std::vector<uint8_t> Rom;
	uint8_t Ram[0x2000] = {}, Picture[0x1000] = {}, Shades[128 * 32] = {};
	uint8_t Bank = 0, Register = 0, Page = 0, Latch = 0, State = 0;
	bool Busy = false;
	int Ahead = 0, FrameIn = 0;
};

// Brian Schmidt's Mouse Trap: twelve voices of 8 bit samples and one of packed ones, mixed in stereo (here to one channel)
class Bsmt2000
{
public:
	static constexpr int Rate = 24000;
	void Reset();
	void Write(uint8_t reg, uint16_t value);
	float Sample(const std::vector<uint8_t>& rom);

private:
	uint16_t Registers[0x80] = {};
	uint32_t At[12] = {}; // 11 bits of fraction
	uint32_t PackedAt = 0;
	int PackedStep = 0, Predicted = 0, Delta = 10;
};

class WhitestarSound : public M6809
{
public:
	bool Load(const std::vector<std::string>& paths); // the program (U7), then the samples (U17, U21, U36, U37)
	void PowerOn();
	void Command(uint8_t value) { Latch = value; }
	void Run(int cycles);

	void SetRate(int samplesPerSecond) { OutStep = 2000000.0 / samplesPerSecond; }
	std::vector<float> Out; // what was played since the owner emptied it

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	std::vector<uint8_t> Rom, Samples;
	uint8_t Ram[0x2000] = {}, Latch = 0xFF, High = 0;
	Bsmt2000 Chip;
	int Ahead = 0, FirqIn = 0;
	double ChipIn = 0, OutIn = 0, OutStep = 2000000.0 / 44100;
	float Level = 0, Smooth = 0;
};

class WhitestarBoard : public M6809
{
public:
	bool Load(const std::string& cpu, const std::string& display);
	void PowerOn();
	void Run(double seconds);

	void Switch(int number, bool closed);       // 1..64, as in the manual
	void Pulse(int number, double seconds = 0.04);
	bool SwitchState(int number) const { return Matrix[(number - 1) / 8] >> ((number - 1) % 8) & 1; }
	void Dedicated(int bit, bool closed);       // 0 left flipper button, 1 its end of stroke, 2 right, 3 its; 5-7 the coin door's
	bool Coil(int number) const;                // 1..32; on, or was within the last moments
	bool CoilNow(int number) const { return CoilOn[number]; }
	bool TakeCoil(int number);                  // true once for every time it was switched on
	float Lamp(int number) const { return LampLevel[(number - 1) / 8][(number - 1) % 8]; } // 1..80: 0..1
	const uint8_t* Dots() const { return Display.Dots(); }

	uint8_t Peek(uint16_t address) const { return Ram[address & 0x1FFF]; }
	std::vector<uint8_t> SaveRam() const { return std::vector<uint8_t>(Ram, Ram + sizeof Ram); }
	void LoadRam(const std::vector<uint8_t>& ram);

	WhitestarSound Speaker;
	bool Quiet = false; // while time is made up for: the sound board stands still

	uint64_t Clock = 0; // cycles since power on

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	void Coils(int first, uint8_t value);

	WhitestarDisplay Display;
	std::vector<uint8_t> Rom;
	uint8_t Ram[0x2000] = {}, Matrix[8] = {}, Door = 0;
	uint8_t Bank = 0, SwitchColumn = 0, LampRows = 0;
	uint16_t LampColumns = 0;
	double Owed = 0;
	int FirqIn = 0, LampIn = 0;
	struct Timed { int Switch; uint64_t Until; };
	std::vector<Timed> Pulses;
	bool CoilOn[33] = {}, CoilFired[33] = {};
	uint64_t CoilTime[33] = {};
	double LampSum[10][8] = {};
	float LampLevel[10][8] = {};
};
