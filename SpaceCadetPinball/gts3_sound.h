#pragma once

#include "m65c02.h"
#include "oki6295.h"
#include "ym2151.h"

#include <string>
#include <vector>

// The Gottlieb System 3 sound board, after PinMAME's gts80s.c (gts80s_s3): two 6502s at 2 MHz. The Y CPU (yrom1) plays
// the music on a YM2151 (4 MHz) and the speech on an OKI6295 (arom1, arom2); the D CPU (drom1) plays samples on a DAC.
// Both take the command from one latch. APPROXIMATION: the 6502s run on the 65C02 here; their programs use neither the
// NMOS chip's undocumented instructions nor the 65C02's new ones as far as tried.
class Gts3Sound
{
public:
	static constexpr double Hertz = 2000000;
	bool Load(const std::vector<std::string>& roms); // yrom1, drom1, arom1, arom2
	void PowerOn();
	void Command(uint8_t value); // what the game board writes to U5 port A, inverted (PinMAME's sound_data)
	void Run(int cycles);
	void SetRate(int samplesPerSecond) { OutStep = Hertz / samplesPerSecond; }
	std::vector<float> Out; // what was played since the owner emptied it

private:
	struct Cpu : M65C02
	{
		Gts3Sound* Board = nullptr;
		bool Y = true;
		std::vector<uint8_t> Rom;
		uint8_t Ram[0x800] = {};
		uint8_t Read(uint16_t address) override;
		void Write(uint16_t address, uint8_t value) override;
	};
	Cpu YCpu, DCpu;
	Ym2151 Music;
	Oki6295 Speech;
	std::vector<uint8_t> SpeechRom;
	uint8_t Latch = 0, NmiRate = 0, Control = 0, U2 = 0, DacVolume = 0, DacData = 0, MusicRegister = 0;
	bool FirstCommand = true, MusicData = false, NmiEnable = false, ChipSelect = false, SlowSpeech = false;
	int DAhead = 0;
	double NmiIn = 0, MusicIn = 0, SpeechIn = 0, OutIn = 0, OutStep = Hertz / 44100;
	float MusicLevel = 0, SpeechLevel = 0;
	double Sum = 0, Weight = 0, Before = 0, Smooth = 0, SpeechSmooth = 0;
	double NmiPeriod() const;
	void SetControl(uint8_t value);
};
