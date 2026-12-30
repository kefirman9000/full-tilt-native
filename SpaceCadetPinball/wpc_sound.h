#pragma once

#include "m6809.h"
#include "ym2151.h"

#include <string>
#include <vector>

// The WPC sound board before DCS (1990-93): a 6809 with a YM2151 for the music, an 8 bit converter for samples and a
// CVSD decoder (HC55516) for speech. It runs its own program from the sound ROM.
class WpcSoundBoard : public M6809
{
public:
	bool Load(const std::vector<std::string>& romPaths); // U18, U15, U14, as far as the machine has them
	void PowerOn();
	void Command(uint8_t value);  // from the CPU board
	uint8_t Reply(bool status);
	void Run(int cycles);         // 2 MHz

	void SetRate(int samplesPerSecond) { OutStep = 2000000.0 / samplesPerSecond; }
	std::vector<float> Out;       // what was played since the owner emptied it

protected:
	uint8_t Read(uint16_t address) override;
	void Write(uint16_t address, uint8_t value) override;

private:
	void ClockSpeech();

	std::vector<uint8_t> Roms[3];
	uint8_t Ram[0x2000] = {}, Bank = 0;
	uint8_t Latch = 0, Answer = 0, MusicRegister = 0;
	bool Answered = false;
	Ym2151 Music;
	double MusicIn = 0, OutIn = 0, OutStep = 2000000.0 / 44100, Sum = 0, Weight = 0, Before = 0, Smooth = 0;
	float MusicLevel = 0, SampleLevel = 0, SpeechLevel = 0;
	int Ahead = 0, Volume = 0xFF;
	int SpeechBits = 0, SpeechBit = 0;
	double SpeechStep = 0, SpeechSum = 0;
};
