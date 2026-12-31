#pragma once

#include "m6809.h"

#include <cstdint>
#include <string>
#include <vector>

// The CPU board of a Williams / Bally WPC machine with the Fliptronics board and a dot matrix display (1991-93).
// Or, after Make95, that of a WPC-95 machine (1995-98): a security chip between program and switches, more display pages in
// view, the flippers on other ports. (WPC-S of 1994-95 is in between and not here.)
// It runs the machine's own program, from the ROM file the user supplies; the engine is its playfield: it closes
// switches and reads coils, lamps, general illumination and the display.
class WpcBoard : public M6809
{
public:
	// game: the machine's number, the first three digits of its serial number, which its program asks the security chip for
	void Make95(int game);
	bool Load(const std::string& romPath);
	void PowerOn();
	void Run(double seconds);

	void Switch(int number, bool closed);       // 11..88, as in the manual, 91..98 the clock's; optos are turned round here
	void Pulse(int number, double seconds = 0.04);
	bool SwitchState(int number) const;
	void SetOpto(int number);                   // closed while no ball is there
	void Cabinet(int bit, bool closed);         // coin door: 0-2 coins, 3 the fourth, 4 escape, 5 down, 6 up, 7 enter
	void FlipperButton(int bit, bool closed);   // Fliptronics input column

	bool Coil(int number) const;                // 1..28, 37..44 on the extra driver board (WPC-95: 33..36
	                                            // the upper flippers' circuits, 37..40 the low power ones); on, or was within the last moments
	bool CoilNow(int number) const { return CoilOn[number]; } // for motors, which stop at once
	bool TakeCoil(int number);                  // true once for every time it was switched on
	uint8_t FlipperCoils() const { return Flippers; }
	float Lamp(int number) const;               // 11..88: 0..1, averaged over the matrix
	int Illumination(int string) const;         // 0..8
	const uint8_t* Dots() const { return Shades; } // 128 x 32: 0..3

	uint8_t Peek(uint16_t address) const { return Ram[address & 0x1FFF]; }
	std::vector<uint8_t> SaveRam() const;       // the battery's: settings, audits, high scores
	void LoadRam(const std::vector<uint8_t>& ram);

	virtual void SoundWrite(int, uint8_t) {}    // 0 data, 1 control
	virtual uint8_t SoundRead(int port) { return port ? 0x00 : 0xFF; }
	virtual void SoundRun(int) {}               // cycles at 2 MHz

	uint64_t Clock = 0; // cycles since power on

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	uint8_t ReadPort(uint16_t address);
	void WritePort(uint16_t address, uint8_t value);
	void Tick(int cycles);
	void Coils(int first, uint8_t value, int count = 8);
	uint8_t ReadChip();
	void WriteChip(uint8_t value);
	void ShadeDots();

	std::vector<uint8_t> Rom;
	uint8_t Ram[0x2000] = {}, Port[0x50] = {}, Dmd[16][512] = {}, Shades[128 * 32] = {};
	int Bank = 0;
	double Owed = 0;

	uint8_t Matrix[10] = {}, Inverted[10] = {}, Door = 0, FlipperInput = 0, Flippers = 0;
	struct Timed { int Switch; uint64_t Until; };
	std::vector<Timed> Pulses;

	bool Is95 = false;
	uint8_t Secret[16] = {}, Mix = 0, ChipCount = 0, ChipAsked = 0; // the security chip
	int CodeLeft = 0;

	bool CoilOn[45] = {}, CoilFired[45] = {};
	uint64_t CoilTime[45] = {};
	uint8_t LampRow = 0, LampColumn = 0;
	double LampSum[8][8] = {};
	float LampLevel[8][8] = {};
	uint8_t Triac = 0;
	int GiCount[5] = {}, GiLevel[5] = {};

	int IrqIn = 0, RowIn = 0, Row = 0, LampIn = 0, CrossIn = 0;
	bool Crossed = false, FirqDmd = false, FirqTimer = false;
	int FrameAt = 0;
	uint8_t FrameBits[4][512] = {};
};
