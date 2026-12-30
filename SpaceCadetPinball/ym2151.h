#pragma once

#include <cstdint>

// Yamaha YM2151 (OPM), the music chip of the WPC sound board: 8 voices of 4 operators, two timers.
class Ym2151
{
public:
	static constexpr double Rate = 3579545.0 / 64; // samples a second

	Ym2151();
	void Reset();
	void Write(uint8_t reg, uint8_t value);
	uint8_t Status() const { return Flags; }
	bool Irq() const { return Flags != 0; }
	float Sample(); // the next one, mono, about -1..1; the timers run with it

private:
	enum Phase : uint8_t { Attack, Decay, Sustain, Release };
	struct Operator
	{
		uint32_t Angle = 0, Step = 0;
		int Level = 1023; // attenuation, 3/32 dB a step
		Phase State = Release;
		bool Key = false;
	};
	struct Voice
	{
		Operator Op[4]; // M1, M2, C1, C2, as in the registers
		int Back[2] = {};
	};

	uint8_t Reg[256] = {};
	Voice Voices[8];
	uint8_t Flags = 0;
	int TimerA = 0, TimerB = 0, TimerBPart = 0;
	uint32_t EnvelopeClock = 0, Lfo = 0;
	int EnvelopePart = 0, Amplitude = 0, Vibrato = 0;
	uint8_t AmDepth = 0, PmDepth = 0;
	uint32_t Noise = 1, NoisePart = 0;

	int KeyCode(int voice) const { return Reg[0x28 + voice] >> 2 & 31; }
	void Tune(int voice);
	void RunEnvelope(int voice, int op);
	void RunLfo();
	int Output(int voice, int op, int modulation) const;
};
