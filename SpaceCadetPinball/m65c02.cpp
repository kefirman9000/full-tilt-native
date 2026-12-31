#include "m65c02.h"

// Base cycles of each opcode (Rockwell R65C02); page crossings, taken branches and decimal arithmetic add theirs.
// Undefined opcodes are the 65C02's NOPs of one, two or three bytes.
static const uint8_t Cycles[256] = {
	7, 6, 2, 1, 5, 3, 5, 5, 3, 2, 2, 1, 6, 4, 6, 5, // 0x
	2, 5, 5, 1, 5, 4, 6, 5, 2, 4, 2, 1, 6, 4, 6, 5, // 1x
	6, 6, 2, 1, 3, 3, 5, 5, 4, 2, 2, 1, 4, 4, 6, 5, // 2x
	2, 5, 5, 1, 4, 4, 6, 5, 2, 4, 2, 1, 4, 4, 6, 5, // 3x
	6, 6, 2, 1, 3, 3, 5, 5, 3, 2, 2, 1, 3, 4, 6, 5, // 4x
	2, 5, 5, 1, 4, 4, 6, 5, 2, 4, 3, 1, 8, 4, 6, 5, // 5x
	6, 6, 2, 1, 3, 3, 5, 5, 4, 2, 2, 1, 6, 4, 6, 5, // 6x
	2, 5, 5, 1, 4, 4, 6, 5, 2, 4, 4, 1, 6, 4, 6, 5, // 7x
	3, 6, 2, 1, 3, 3, 3, 5, 2, 2, 2, 1, 4, 4, 4, 5, // 8x
	2, 6, 5, 1, 4, 4, 4, 5, 2, 5, 2, 1, 4, 5, 5, 5, // 9x
	2, 6, 2, 1, 3, 3, 3, 5, 2, 2, 2, 1, 4, 4, 4, 5, // Ax
	2, 5, 5, 1, 4, 4, 4, 5, 2, 4, 2, 1, 4, 4, 4, 5, // Bx
	2, 6, 2, 1, 3, 3, 5, 5, 2, 2, 2, 1, 4, 4, 6, 5, // Cx
	2, 5, 5, 1, 4, 4, 6, 5, 2, 4, 3, 1, 4, 4, 7, 5, // Dx
	2, 6, 2, 1, 3, 3, 5, 5, 2, 2, 2, 1, 4, 4, 6, 5, // Ex
	2, 5, 5, 1, 4, 4, 6, 5, 2, 4, 4, 1, 4, 4, 7, 5, // Fx
};

void M65C02::Reset()
{
	S = 0xFD;
	P = U | I;
	NmiPending = Waiting = Stopped = false;
	PC = Read16(0xFFFC);
}

void M65C02::Interrupt(uint16_t vector, bool brk)
{
	Push(PC >> 8);
	Push(PC & 0xFF);
	Push(static_cast<uint8_t>(((P | U) & ~B) | (brk ? B : 0)));
	P = (P | I) & ~D; // the 65C02 clears decimal mode on any interrupt
	PC = Read16(vector);
}

uint16_t M65C02::Indexed(uint16_t base, uint8_t index, bool always)
{
	uint16_t at = static_cast<uint16_t>(base + index);
	if (always || (at & 0xFF00) != (base & 0xFF00))
		Extra++;
	return at;
}

void M65C02::Adc(uint8_t v)
{
	int carry = P & C;
	if (!(P & D))
	{
		int sum = A + v + carry;
		Flag(V, ~(A ^ v) & (A ^ sum) & 0x80);
		Flag(C, sum > 0xFF);
		A = NZ(static_cast<uint8_t>(sum));
		return;
	}
	Extra++;
	int lo = (A & 0x0F) + (v & 0x0F) + carry;
	if (lo > 9)
		lo += 6;
	int hi = (A >> 4) + (v >> 4) + (lo > 0x0F);
	Flag(V, ~(A ^ v) & (A ^ (hi << 4)) & 0x80);
	if (hi > 9)
		hi += 6;
	Flag(C, hi > 0x0F);
	A = NZ(static_cast<uint8_t>(hi << 4 | (lo & 0x0F)));
}

void M65C02::Sbc(uint8_t v)
{
	int borrow = !(P & C);
	int diff = A - v - borrow;
	Flag(V, (A ^ v) & (A ^ diff) & 0x80);
	if (!(P & D))
	{
		Flag(C, diff >= 0);
		A = NZ(static_cast<uint8_t>(diff));
		return;
	}
	Extra++;
	int lo = (A & 0x0F) - (v & 0x0F) - borrow;
	int hi = (A >> 4) - (v >> 4);
	if (lo & 0x10)
	{
		lo -= 6;
		hi--;
	}
	if (hi & 0x10)
		hi -= 6;
	Flag(C, diff >= 0);
	A = NZ(static_cast<uint8_t>(hi << 4 | (lo & 0x0F)));
}

void M65C02::Branch(bool taken)
{
	auto offset = static_cast<int8_t>(Fetch());
	if (!taken)
		return;
	uint16_t to = static_cast<uint16_t>(PC + offset);
	Extra += (to & 0xFF00) != (PC & 0xFF00) ? 2 : 1;
	PC = to;
}

int M65C02::Step()
{
	if (Stopped)
		return 1;
	if (NmiPending)
	{
		NmiPending = Waiting = false;
		Interrupt(0xFFFA, false);
		return 7;
	}
	if (IrqLine && !(P & I))
	{
		Waiting = false;
		Interrupt(0xFFFE, false);
		return 7;
	}
	if (Waiting)
		return 1;

	Extra = 0;
	uint8_t op = Fetch();
	// effective addresses of the addressing modes
	auto zp = [&] { return static_cast<uint16_t>(Fetch()); };
	auto zpx = [&] { return static_cast<uint16_t>(static_cast<uint8_t>(Fetch() + X)); };
	auto zpy = [&] { return static_cast<uint16_t>(static_cast<uint8_t>(Fetch() + Y)); };
	auto abs = [&] { return Fetch16(); };
	auto absx = [&](bool always = false) { return Indexed(Fetch16(), X, always); };
	auto absy = [&](bool always = false) { return Indexed(Fetch16(), Y, always); };
	auto indx = [&] { return ReadZp16(static_cast<uint8_t>(Fetch() + X)); };
	auto indy = [&](bool always = false) { return Indexed(ReadZp16(Fetch()), Y, always); };
	auto ind = [&] { return ReadZp16(Fetch()); };
	// the group 1 operations (ORA AND EOR ADC STA LDA CMP SBC) share their modes: aaa bbb 01, and 0x12 + 0x20 n: (zp)
	auto group1 = [&](int a, uint16_t at) {
		switch (a)
		{
		case 0: A = NZ(A | Read(at)); break;
		case 1: A = NZ(A & Read(at)); break;
		case 2: A = NZ(A ^ Read(at)); break;
		case 3: Adc(Read(at)); break;
		case 4: Write(at, A); break;
		case 5: A = NZ(Read(at)); break;
		case 6: Compare(A, Read(at)); break;
		case 7: Sbc(Read(at)); break;
		}
	};
	auto asl = [&](uint8_t v) { Flag(C, v & 0x80); return NZ(static_cast<uint8_t>(v << 1)); };
	auto lsr = [&](uint8_t v) { Flag(C, v & 1); return NZ(static_cast<uint8_t>(v >> 1)); };
	auto rol = [&](uint8_t v) { int c = P & C; Flag(C, v & 0x80); return NZ(static_cast<uint8_t>(v << 1 | c)); };
	auto ror = [&](uint8_t v) { int c = P & C; Flag(C, v & 1); return NZ(static_cast<uint8_t>(v >> 1 | c << 7)); };
	auto bit = [&](uint8_t v, bool imm) {
		Flag(Z, (A & v) == 0);
		if (!imm)
		{
			Flag(N, v & 0x80);
			Flag(V, v & 0x40);
		}
	};

	int low = op & 0x1F;
	if ((op & 3) == 1) // group 1
	{
		int a = op >> 5;
		uint16_t at = 0;
		switch ((op >> 2) & 7)
		{
		case 0: at = indx(); break;
		case 1: at = zp(); break;
		case 2: // immediate (STA # does not exist: 0x89 is BIT #, handled below)
			if (a == 4)
				break;
			at = PC++;
			break;
		case 3: at = abs(); break;
		case 4: at = indy(a == 4); break;
		case 5: at = zpx(); break;
		case 6: at = absy(a == 4); break;
		case 7: at = absx(a == 4); break;
		}
		if (op != 0x89)
		{
			group1(a, at);
			return Cycles[op] + (a == 4 ? 0 : Extra);
		}
	}
	if (low == 0x12) // (zp)
	{
		group1(op >> 5, ind());
		return Cycles[op] + Extra;
	}
	if ((op & 0x0F) == 0x07) // RMBn / SMBn zp
	{
		uint16_t at = zp();
		uint8_t mask = static_cast<uint8_t>(1 << ((op >> 4) & 7));
		uint8_t v = Read(at);
		Write(at, op & 0x80 ? v | mask : v & ~mask);
		return Cycles[op];
	}
	if ((op & 0x0F) == 0x0F) // BBRn / BBSn zp, rel
	{
		uint8_t v = Read(zp());
		bool set = v & (1 << ((op >> 4) & 7));
		Branch((op & 0x80) ? set : !set);
		return Cycles[op] + Extra; // a taken one costs one more (two with a page crossing)
	}

	switch (op)
	{
	// ---- loads, stores ----
	case 0xA0: Y = NZ(Fetch()); break;
	case 0xA4: Y = NZ(Read(zp())); break;
	case 0xB4: Y = NZ(Read(zpx())); break;
	case 0xAC: Y = NZ(Read(abs())); break;
	case 0xBC: Y = NZ(Read(absx())); break;
	case 0xA2: X = NZ(Fetch()); break;
	case 0xA6: X = NZ(Read(zp())); break;
	case 0xB6: X = NZ(Read(zpy())); break;
	case 0xAE: X = NZ(Read(abs())); break;
	case 0xBE: X = NZ(Read(absy())); break;
	case 0x84: Write(zp(), Y); break;
	case 0x94: Write(zpx(), Y); break;
	case 0x8C: Write(abs(), Y); break;
	case 0x86: Write(zp(), X); break;
	case 0x96: Write(zpy(), X); break;
	case 0x8E: Write(abs(), X); break;
	case 0x64: Write(zp(), 0); break;
	case 0x74: Write(zpx(), 0); break;
	case 0x9C: Write(abs(), 0); break;
	case 0x9E: Write(absx(true), 0); Extra = 0; break;
	// ---- transfers, stack ----
	case 0xAA: X = NZ(A); break;
	case 0xA8: Y = NZ(A); break;
	case 0x8A: A = NZ(X); break;
	case 0x98: A = NZ(Y); break;
	case 0xBA: X = NZ(S); break;
	case 0x9A: S = X; break;
	case 0x48: Push(A); break;
	case 0xDA: Push(X); break;
	case 0x5A: Push(Y); break;
	case 0x08: Push(P | B | U); break;
	case 0x68: A = NZ(Pull()); break;
	case 0xFA: X = NZ(Pull()); break;
	case 0x7A: Y = NZ(Pull()); break;
	case 0x28: P = Pull() | U; P &= ~B; break;
	// ---- read-modify-write ----
	case 0x0A: A = asl(A); break;
	case 0x4A: A = lsr(A); break;
	case 0x2A: A = rol(A); break;
	case 0x6A: A = ror(A); break;
	case 0x1A: A = NZ(static_cast<uint8_t>(A + 1)); break;
	case 0x3A: A = NZ(static_cast<uint8_t>(A - 1)); break;
	case 0x06: case 0x16: case 0x0E: case 0x1E:
	case 0x46: case 0x56: case 0x4E: case 0x5E:
	case 0x26: case 0x36: case 0x2E: case 0x3E:
	case 0x66: case 0x76: case 0x6E: case 0x7E:
	case 0xC6: case 0xD6: case 0xCE: case 0xDE:
	case 0xE6: case 0xF6: case 0xEE: case 0xFE:
	{
		uint16_t at = 0;
		switch ((op >> 2) & 7)
		{
		case 1: at = zp(); break;
		case 3: at = abs(); break;
		case 5: at = zpx(); break;
		case 7: at = absx(); if (op >= 0xC0) Extra = 0; break; // INC / DEC abs,x take 7 always
		}
		uint8_t v = Read(at);
		switch (op >> 5)
		{
		case 0: v = asl(v); break;
		case 1: v = rol(v); break;
		case 2: v = lsr(v); break;
		case 3: v = ror(v); break;
		case 6: v = NZ(static_cast<uint8_t>(v - 1)); break;
		case 7: v = NZ(static_cast<uint8_t>(v + 1)); break;
		}
		Write(at, v);
		break;
	}
	case 0x04: case 0x0C: case 0x14: case 0x1C: // TSB / TRB
	{
		uint16_t at = op & 8 ? abs() : zp();
		uint8_t v = Read(at);
		Flag(Z, (A & v) == 0);
		Write(at, op & 0x10 ? v & ~A : v | A);
		break;
	}
	// ---- compares, bit ----
	case 0xE0: Compare(X, Fetch()); break;
	case 0xE4: Compare(X, Read(zp())); break;
	case 0xEC: Compare(X, Read(abs())); break;
	case 0xC0: Compare(Y, Fetch()); break;
	case 0xC4: Compare(Y, Read(zp())); break;
	case 0xCC: Compare(Y, Read(abs())); break;
	case 0x89: bit(Fetch(), true); break;
	case 0x24: bit(Read(zp()), false); break;
	case 0x34: bit(Read(zpx()), false); break;
	case 0x2C: bit(Read(abs()), false); break;
	case 0x3C: bit(Read(absx()), false); break;
	// ---- registers ----
	case 0xE8: X = NZ(static_cast<uint8_t>(X + 1)); break;
	case 0xC8: Y = NZ(static_cast<uint8_t>(Y + 1)); break;
	case 0xCA: X = NZ(static_cast<uint8_t>(X - 1)); break;
	case 0x88: Y = NZ(static_cast<uint8_t>(Y - 1)); break;
	case 0x18: Flag(C, false); break;
	case 0x38: Flag(C, true); break;
	case 0x58: Flag(I, false); break;
	case 0x78: Flag(I, true); break;
	case 0xB8: Flag(V, false); break;
	case 0xD8: Flag(D, false); break;
	case 0xF8: Flag(D, true); break;
	// ---- jumps, branches ----
	case 0x4C: PC = Fetch16(); break;
	case 0x6C: PC = Read16(Fetch16()); break; // the 65C02 has no page wrap bug
	case 0x7C: PC = Read16(static_cast<uint16_t>(Fetch16() + X)); break;
	case 0x20:
	{
		uint16_t to = Fetch16();
		uint16_t back = static_cast<uint16_t>(PC - 1);
		Push(back >> 8);
		Push(back & 0xFF);
		PC = to;
		break;
	}
	case 0x60: { uint16_t lo = Pull(); PC = static_cast<uint16_t>((lo | Pull() << 8) + 1); break; }
	case 0x40: { P = (Pull() | U) & ~B; uint16_t lo = Pull(); PC = static_cast<uint16_t>(lo | Pull() << 8); break; }
	case 0x00: PC++; Interrupt(0xFFFE, true); break;
	case 0x10: Branch(!(P & N)); break;
	case 0x30: Branch(P & N); break;
	case 0x50: Branch(!(P & V)); break;
	case 0x70: Branch(P & V); break;
	case 0x90: Branch(!(P & C)); break;
	case 0xB0: Branch(P & C); break;
	case 0xD0: Branch(!(P & Z)); break;
	case 0xF0: Branch(P & Z); break;
	case 0x80: Branch(true); Extra--; break; // BRA's 3 cycles include the taken one
	// ---- NOPs ----
	case 0x02: case 0x22: case 0x42: case 0x62: case 0x82: case 0xC2: case 0xE2: PC++; break;
	case 0x44: case 0x54: case 0xD4: case 0xF4: PC++; break;
	case 0x5C: case 0xDC: case 0xFC: PC += 2; break;
	default: break; // 0xEA and the one byte NOPs (x3, xB)
	}
	return Cycles[op] + Extra;
}
