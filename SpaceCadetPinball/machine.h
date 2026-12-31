#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// A pinball machine's boards, whoever made them, as a table converted from Visual Pinball sees them (romtable.cpp).
// Switches, coils and lamps have the numbers of the machine's manual.
class Machine
{
public:
	// "wpc": Williams / Bally 1991-93 (wpc.h). "wpc95:559": theirs of 1995-98, with the machine's number. "whitestar": Sega / Stern 1995-2004 (whitestar.h). Else null
	static std::unique_ptr<Machine> Make(const std::string& board);
	virtual ~Machine() = default;

	virtual bool Load(const std::string& cpu, const std::string& display, const std::vector<std::string>& sound) = 0;
	virtual void PowerOn() = 0;
	virtual void Run(float seconds) = 0;

	virtual void Switch(int number, bool closed) = 0;
	virtual void Pulse(int number, double seconds = 0.04) = 0;
	virtual bool SwitchState(int number) const = 0;
	virtual void SetOpto(int) {}                     // a light beam: closed while no ball is there
	virtual void Coin() = 0;                         // drops one in; takes its time
	virtual void FlipperButton(bool left, bool down) = 0;
	virtual bool FlipperUp(const std::string& place) const = 0; // lowerleft, ... on WPC; coilN
	virtual void EndOfStroke(bool left, bool upper, bool closed) = 0;

	virtual bool Coil(int number) const = 0;         // on, or was within the last moments
	virtual bool CoilNow(int number) const = 0;
	virtual bool TakeCoil(int number) = 0;           // true once for every time it was switched on
	virtual float Lamp(int number) const = 0;
	virtual const uint8_t* Dots() const = 0;         // 128 x 32: 0..3
	virtual uint8_t Peek(int address) const = 0;
	virtual std::vector<uint8_t> SaveRam() const = 0;
	virtual void LoadRam(const std::vector<uint8_t>& ram) = 0;

	virtual std::vector<float>& Sound() = 0;         // what was played since the owner emptied it
	virtual void SetRate(int samplesPerSecond) = 0;
	virtual void RestartSound() = 0;

	bool Quiet = false;                              // while time is made up for: no sound
	int LastCoil = 44, StartSwitch = 13, TiltSwitch = 14, LastSwitch = 98;
	int CoinsAPlayer = 2;
	float BootTime = 24;                             // its tests, up to the attract mode
};
