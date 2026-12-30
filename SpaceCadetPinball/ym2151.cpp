#include "pch.h"
#include "ym2151.h"

#include <algorithm>
#include <cmath>

namespace
{
	int SineLog[256], Power[256];
	double Pitch[768];

	const uint8_t Detune[32][4] = {
		{0, 0, 1, 2}, {0, 0, 1, 2}, {0, 0, 1, 2}, {0, 0, 1, 2}, {0, 1, 2, 2}, {0, 1, 2, 3}, {0, 1, 2, 3}, {0, 1, 2, 3},
		{0, 1, 2, 4}, {0, 1, 3, 4}, {0, 1, 3, 4}, {0, 1, 3, 5}, {0, 2, 4, 5}, {0, 2, 4, 6}, {0, 2, 4, 6}, {0, 2, 5, 7},
		{0, 2, 5, 8}, {0, 3, 6, 8}, {0, 3, 6, 9}, {0, 3, 7, 10}, {0, 4, 8, 11}, {0, 4, 8, 12}, {0, 4, 9, 13},
		{0, 5, 10, 14}, {0, 5, 11, 16}, {0, 6, 12, 17}, {0, 6, 13, 19}, {0, 7, 14, 20}, {0, 8, 16, 22}, {0, 8, 16, 22},
		{0, 8, 16, 22}, {0, 8, 16, 22}};
	const int CoarseDetune[] = {0, 384, 500, 608}; // in 1/64 of a semitone

	int EnvelopeStep(int rate, int phase) // how far a level moves, at one of eight moments
	{
		static const uint8_t slow[4][8] = {
			{0, 1, 0, 1, 0, 1, 0, 1}, {0, 1, 0, 1, 1, 1, 0, 1}, {0, 1, 1, 1, 0, 1, 1, 1}, {0, 1, 1, 1, 1, 1, 1, 1}};
		static const uint8_t fast[4][8] = {
			{1, 1, 1, 1, 1, 1, 1, 1}, {1, 1, 1, 2, 1, 1, 1, 2}, {1, 2, 1, 2, 1, 2, 1, 2}, {1, 2, 2, 2, 1, 2, 2, 2}};
		if (rate < 2)
			return 0;
		if (rate < 48)
			return slow[rate & 3][phase];
		return rate >= 60 ? 8 : fast[rate & 3][phase] << ((rate >> 2) - 12);
	}
}

Ym2151::Ym2151()
{
	for (int k = 0; k < 256; k++)
	{
		SineLog[k] = static_cast<int>(std::lround(-std::log2(std::sin((2 * k + 1) * 3.14159265358979 / 1024)) * 256));
		Power[k] = static_cast<int>(std::lround(std::pow(2.0, 1 - (k + 1) / 256.0) * 1024));
	}
	for (int k = 0; k < 768; k++) // C sharp of octave 4 upwards; A is 440 Hz
		Pitch[k] = 440 * std::pow(2.0, (k / 64.0 - 8) / 12) * 1048576 / Rate;
	Reset();
}

void Ym2151::Reset()
{
	for (auto& r : Reg)
		r = 0;
	for (auto& v : Voices)
		v = Voice();
	Flags = AmDepth = PmDepth = 0;
	TimerA = TimerB = TimerBPart = EnvelopePart = Amplitude = Vibrato = 0;
	EnvelopeClock = Lfo = NoisePart = 0;
	Noise = 1;
}

void Ym2151::Write(uint8_t reg, uint8_t value)
{
	auto before = Reg[reg];
	Reg[reg] = value;
	if (reg == 0x08) // keys
	{
		static const int bit[] = {3, 5, 4, 6};
		auto& voice = Voices[value & 7];
		for (int k = 0; k < 4; k++)
		{
			auto& op = voice.Op[k];
			bool key = value >> bit[k] & 1;
			if (key && !op.Key)
			{
				op.Angle = 0;
				op.State = Attack;
				int slot = k * 8 + (value & 7);
				int rate = (Reg[0x80 + slot] & 31) * 2;
				if (rate && rate + (KeyCode(value & 7) >> (3 - (Reg[0x80 + slot] >> 6))) >= 62)
					op.Level = 0;
			}
			else if (!key && op.Key)
				op.State = Release;
			op.Key = key;
		}
	}
	else if (reg == 0x14) // timers
	{
		if (value & 0x10)
			Flags &= ~1;
		if (value & 0x20)
			Flags &= ~2;
		if (value & 1 && !(before & 1))
			TimerA = 1024 - (Reg[0x10] << 2 | (Reg[0x11] & 3));
		if (value & 2 && !(before & 2))
		{
			TimerB = 256 - Reg[0x12];
			TimerBPart = 16;
		}
	}
	else if (reg == 0x19)
		(value & 0x80 ? PmDepth : AmDepth) = value & 0x7F;
	else if (reg >= 0x28 && reg < 0x40)
		Tune(reg & 7);
	else if ((reg >= 0x40 && reg < 0x60) || (reg >= 0xC0 && reg < 0xE0))
		Tune(reg & 7);
}

void Ym2151::Tune(int v)
{
	int code = Reg[0x28 + v], note = code & 15;
	int base = (code >> 4 & 7) * 768 + (note - (note >> 2)) * 64 + (Reg[0x30 + v] >> 2);
	int depth = Reg[0x38 + v] >> 4 & 7;
	if (depth)
		base += depth < 6 ? Vibrato >> (6 - depth) : Vibrato * (1 << (depth - 5));
	for (int k = 0; k < 4; k++)
	{
		int slot = k * 8 + v;
		int pitch = std::max(0, std::min(base + CoarseDetune[Reg[0xC0 + slot] >> 6], 8 * 768 - 1));
		int step = static_cast<int>(std::ldexp(Pitch[pitch % 768], pitch / 768 - 4));
		int fine = Reg[0x40 + slot] >> 4 & 7;
		int shift = Detune[KeyCode(v)][fine & 3];
		step = std::max(0, step + (fine & 4 ? -shift : shift));
		int times = Reg[0x40 + slot] & 15;
		Voices[v].Op[k].Step = times ? step * times : step / 2;
	}
}

void Ym2151::RunEnvelope(int v, int k)
{
	auto& op = Voices[v].Op[k];
	int slot = k * 8 + v;
	int d1l = Reg[0xE0 + slot] >> 4, sustain = d1l == 15 ? 31 << 5 : d1l << 5;
	if (op.State == Attack && op.Level <= 0)
		op.State = Decay;
	if (op.State == Decay && op.Level >= sustain)
		op.State = Sustain;
	int rate = 0;
	switch (op.State)
	{
	case Attack: rate = (Reg[0x80 + slot] & 31) * 2; break;
	case Decay: rate = (Reg[0xA0 + slot] & 31) * 2; break;
	case Sustain: rate = (Reg[0xC0 + slot] & 31) * 2; break;
	case Release: rate = (Reg[0xE0 + slot] & 15) * 4 + 2; break;
	}
	if (!rate)
		return;
	rate = std::min(63, rate + (KeyCode(v) >> (3 - (Reg[0x80 + slot] >> 6))));
	int shift = std::max(0, 11 - (rate >> 2));
	if (EnvelopeClock & ((1u << shift) - 1))
		return;
	int step = EnvelopeStep(rate, EnvelopeClock >> shift & 7);
	if (op.State == Attack)
	{
		if (rate >= 62)
			op.Level = 0;
		else
			op.Level += (~op.Level * step) >> 4;
		op.Level = std::max(op.Level, 0);
	}
	else
		op.Level = std::min(op.Level + step, 1023);
}

void Ym2151::RunLfo()
{
	int rate = Reg[0x18];
	Lfo += static_cast<uint32_t>(0x10 | (rate & 15)) << (rate >> 4);
	if (Reg[0x01] & 2)
		Lfo = 0;
	int at = Lfo >> 22 & 255, am = 0, pm = 0;
	switch (Reg[0x1B] & 3)
	{
	case 0: am = 255 - at; pm = at < 128 ? at : at - 256; break;
	case 1: am = at < 128 ? 255 : 0; pm = at < 128 ? 127 : -128; break;
	case 2:
		am = at < 128 ? 255 - at * 2 : at * 2 - 256;
		pm = at < 64 ? at * 2 : at < 192 ? 255 - at * 2 : at * 2 - 512;
		break;
	default: am = Noise & 255; pm = am - 128; break;
	}
	Amplitude = am * AmDepth >> 7;
	int vibrato = pm * PmDepth / 128;
	if (vibrato == Vibrato)
		return;
	Vibrato = vibrato;
	for (int v = 0; v < 8; v++)
		if (Reg[0x38 + v] & 0x70)
			Tune(v);
}

int Ym2151::Output(int v, int k, int modulation) const
{
	auto& op = Voices[v].Op[k];
	int slot = k * 8 + v;
	int level = op.Level + ((Reg[0x60 + slot] & 127) << 3);
	int depth = Reg[0x38 + v] & 3;
	if (depth && Reg[0xA0 + slot] & 0x80)
		level += Amplitude << (depth - 1);
	if (level >= 1023)
		return 0;
	int angle = (static_cast<int>(op.Angle >> 10) + modulation) & 1023;
	int loss = SineLog[angle & 256 ? 255 - (angle & 255) : angle & 255] + (level << 2);
	int value = loss >> 8 > 12 ? 0 : (Power[loss & 255] << 2) >> (loss >> 8);
	return angle & 512 ? -value : value;
}

float Ym2151::Sample()
{
	if (Reg[0x14] & 1 && --TimerA <= 0)
	{
		TimerA = 1024 - (Reg[0x10] << 2 | (Reg[0x11] & 3));
		if (Reg[0x14] & 4)
			Flags |= 1;
	}
	if (Reg[0x14] & 2 && --TimerBPart <= 0)
	{
		TimerBPart = 16;
		if (--TimerB <= 0)
		{
			TimerB = 256 - Reg[0x12];
			if (Reg[0x14] & 8)
				Flags |= 2;
		}
	}
	RunLfo();
	NoisePart += 2;
	if (NoisePart >= static_cast<uint32_t>(32 - (Reg[0x0F] & 31)))
	{
		NoisePart = 0;
		Noise = Noise >> 1 | ((Noise ^ Noise >> 3) & 1) << 16;
	}
	if (++EnvelopePart == 3)
	{
		EnvelopePart = 0;
		EnvelopeClock++;
		for (int v = 0; v < 8; v++)
			for (int k = 0; k < 4; k++)
				RunEnvelope(v, k);
	}
	int sum = 0;
	for (int v = 0; v < 8; v++)
	{
		auto& voice = Voices[v];
		int control = Reg[0x20 + v], back = control >> 3 & 7;
		int first = Output(v, 0, back ? (voice.Back[0] + voice.Back[1]) >> (10 - back) : 0);
		voice.Back[0] = voice.Back[1];
		voice.Back[1] = first;
		// operators in the order the data sheet numbers them: M1, C1, M2, C2
		auto c1 = [&](int m) { return Output(v, 2, m >> 1); };
		auto m2 = [&](int m) { return Output(v, 1, m >> 1); };
		auto c2 = [&](int m)
		{
			if (v == 7 && Reg[0x0F] & 0x80)
			{
				int level = Voices[7].Op[3].Level + ((Reg[0x7F] & 127) << 3);
				return level >= 1023 ? 0 : (1023 - level) * (Noise & 1 ? 2 : -2);
			}
			return Output(v, 3, m >> 1);
		};
		int out = 0;
		switch (control & 7)
		{
		case 0: out = c2(m2(c1(first))); break;
		case 1: out = c2(m2(first + c1(0))); break;
		case 2: out = c2(first + m2(c1(0))); break;
		case 3: out = c2(c1(first) + m2(0)); break;
		case 4: out = c1(first) + c2(m2(0)); break;
		case 5: out = c1(first) + m2(first) + c2(first); break;
		case 6: out = c1(first) + m2(0) + c2(0); break;
		default: out = first + c1(0) + m2(0) + c2(0); break;
		}
		if (control & 0xC0)
			sum += out;
		for (auto& op : voice.Op)
			op.Angle = (op.Angle + op.Step) & 0xFFFFF;
	}
	return std::max(-1.0f, std::min(1.0f, sum / 32768.0f));
}
