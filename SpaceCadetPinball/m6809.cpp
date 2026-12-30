#include "pch.h"
#include "m6809.h"

void M6809::Reset()
{
	DP = 0;
	CC = I | F;
	IrqLine = FirqLine = Syncing = Waiting = false;
	PC = Read16(0xFFFE);
}

void M6809::PushAll()
{
	Push16(S, PC);
	Push16(S, U);
	Push16(S, Y);
	Push16(S, X);
	Push(S, DP);
	Push(S, B);
	Push(S, A);
	Push(S, CC);
}

void M6809::Interrupt(uint16_t vector, bool whole, uint8_t mask)
{
	if (Waiting) // CWAI has stacked everything already
		Cycles += 7;
	else if (whole)
	{
		CC |= E;
		PushAll();
		Cycles += 19;
	}
	else
	{
		CC &= ~E;
		Push16(S, PC);
		Push(S, CC);
		Cycles += 10;
	}
	Waiting = false;
	CC |= mask;
	PC = Read16(vector);
}

int M6809::Step()
{
	Cycles = 0;
	if (Syncing && (IrqLine || FirqLine))
		Syncing = false;
	if (FirqLine && !(CC & F))
		Interrupt(0xFFF6, false, I | F);
	else if (IrqLine && !(CC & I))
		Interrupt(0xFFF8, true, I);
	else if (Syncing || Waiting)
		return 2;
	Execute(Fetch());
	return Cycles;
}

uint16_t M6809::Indexed()
{
	auto post = Fetch();
	uint16_t* const registers[] = {&X, &Y, &U, &S};
	auto& r = *registers[post >> 5 & 3];
	if (!(post & 0x80))
	{
		Cycles += 1;
		return static_cast<uint16_t>(r + (post & 0x10 ? (post & 0x1F) - 32 : post & 0x1F));
	}
	uint16_t a = 0;
	switch (post & 0x0F)
	{
	case 0x0: a = r; r += 1; Cycles += 2; break;
	case 0x1: a = r; r += 2; Cycles += 3; break;
	case 0x2: r -= 1; a = r; Cycles += 2; break;
	case 0x3: r -= 2; a = r; Cycles += 3; break;
	case 0x4: a = r; break;
	case 0x5: a = r + static_cast<int8_t>(B); Cycles += 1; break;
	case 0x6: a = r + static_cast<int8_t>(A); Cycles += 1; break;
	case 0x8: { auto o = static_cast<int8_t>(Fetch()); a = r + o; Cycles += 1; break; }
	case 0x9: { auto o = Fetch16(); a = r + o; Cycles += 4; break; }
	case 0xB: a = r + D(); Cycles += 4; break;
	case 0xC: { auto o = static_cast<int8_t>(Fetch()); a = PC + o; Cycles += 1; break; }
	case 0xD: { auto o = Fetch16(); a = PC + o; Cycles += 5; break; }
	case 0xF: a = Fetch16(); Cycles += 2; break;
	default: break;
	}
	if (post & 0x10)
	{
		a = Read16(a);
		Cycles += 3;
	}
	return a;
}

uint16_t M6809::Address(int mode)
{
	if (mode == 1)
		return static_cast<uint16_t>(DP << 8 | Fetch());
	return mode == 2 ? Indexed() : Fetch16();
}

uint8_t M6809::Add8(uint8_t a, uint8_t b, int carry)
{
	int r = a + b + carry;
	Flag(H, (a ^ b ^ r) & 0x10);
	Flag(V, (a ^ r) & (b ^ r) & 0x80);
	Flag(C, r & 0x100);
	NZ8(r & 0xFF);
	return r & 0xFF;
}

uint8_t M6809::Sub8(uint8_t a, uint8_t b, int carry)
{
	int r = a - b - carry;
	Flag(V, (a ^ b) & (a ^ r) & 0x80);
	Flag(C, r & 0x100);
	NZ8(r & 0xFF);
	return r & 0xFF;
}

uint16_t M6809::Add16(uint16_t a, uint16_t b)
{
	int r = a + b;
	Flag(V, (a ^ r) & (b ^ r) & 0x8000);
	Flag(C, r & 0x10000);
	NZ16(r & 0xFFFF);
	return r & 0xFFFF;
}

uint16_t M6809::Sub16(uint16_t a, uint16_t b)
{
	int r = a - b;
	Flag(V, (a ^ b) & (a ^ r) & 0x8000);
	Flag(C, r & 0x10000);
	NZ16(r & 0xFFFF);
	return r & 0xFFFF;
}

uint8_t M6809::Modify(int op, uint8_t v)
{
	uint8_t r = 0;
	switch (op)
	{
	case 0x0: return Sub8(0, v, 0); // NEG
	case 0x3: r = ~v; NZ8(r); Flag(V, false); Flag(C, true); return r; // COM
	case 0x4: Flag(C, v & 1); r = v >> 1; NZ8(r); return r; // LSR
	case 0x6: r = v >> 1 | (CC & C) << 7; Flag(C, v & 1); NZ8(r); return r; // ROR
	case 0x7: Flag(C, v & 1); r = (v >> 1) | (v & 0x80); NZ8(r); return r; // ASR
	case 0x8: Flag(C, v & 0x80); Flag(V, (v ^ v << 1) & 0x80); r = v << 1; NZ8(r); return r; // ASL
	case 0x9: r = v << 1 | (CC & C); Flag(C, v & 0x80); Flag(V, (v ^ v << 1) & 0x80); NZ8(r); return r; // ROL
	case 0xA: r = v - 1; Flag(V, v == 0x80); NZ8(r); return r; // DEC
	case 0xC: r = v + 1; Flag(V, v == 0x7F); NZ8(r); return r; // INC
	case 0xD: Logic(v); return v; // TST
	case 0xF: Logic(0); Flag(C, false); return 0; // CLR
	default: return v;
	}
}

bool M6809::Condition(int n) const
{
	bool c = CC & C, v = CC & V, z = CC & Z, neg = CC & N, r = true;
	switch (n >> 1)
	{
	case 0: r = true; break;
	case 1: r = !(c || z); break;
	case 2: r = !c; break;
	case 3: r = !z; break;
	case 4: r = !v; break;
	case 5: r = !neg; break;
	case 6: r = neg == v; break;
	case 7: r = !z && neg == v; break;
	default: break;
	}
	return n & 1 ? !r : r;
}

uint16_t M6809::RegisterValue(int n) const
{
	switch (n)
	{
	case 0: return D();
	case 1: return X;
	case 2: return Y;
	case 3: return U;
	case 4: return S;
	case 5: return PC;
	case 8: return 0xFF00 | A;
	case 9: return 0xFF00 | B;
	case 10: return static_cast<uint16_t>(CC << 8 | CC);
	case 11: return static_cast<uint16_t>(DP << 8 | DP);
	default: return 0xFFFF;
	}
}

void M6809::SetRegister(int n, uint16_t v)
{
	switch (n)
	{
	case 0: SetD(v); break;
	case 1: X = v; break;
	case 2: Y = v; break;
	case 3: U = v; break;
	case 4: S = v; break;
	case 5: PC = v; break;
	case 8: A = v & 0xFF; break;
	case 9: B = v & 0xFF; break;
	case 10: CC = v & 0xFF; break;
	case 11: DP = v & 0xFF; break;
	default: break;
	}
}

void M6809::PushSet(uint16_t& stack, uint16_t other, uint8_t set)
{
	if (set & 0x80) { Push16(stack, PC); Cycles += 2; }
	if (set & 0x40) { Push16(stack, other); Cycles += 2; }
	if (set & 0x20) { Push16(stack, Y); Cycles += 2; }
	if (set & 0x10) { Push16(stack, X); Cycles += 2; }
	if (set & 0x08) { Push(stack, DP); Cycles++; }
	if (set & 0x04) { Push(stack, B); Cycles++; }
	if (set & 0x02) { Push(stack, A); Cycles++; }
	if (set & 0x01) { Push(stack, CC); Cycles++; }
}

void M6809::PullSet(uint16_t& stack, uint16_t& other, uint8_t set)
{
	if (set & 0x01) { CC = Pull(stack); Cycles++; }
	if (set & 0x02) { A = Pull(stack); Cycles++; }
	if (set & 0x04) { B = Pull(stack); Cycles++; }
	if (set & 0x08) { DP = Pull(stack); Cycles++; }
	if (set & 0x10) { X = Pull16(stack); Cycles += 2; }
	if (set & 0x20) { Y = Pull16(stack); Cycles += 2; }
	if (set & 0x40) { other = Pull16(stack); Cycles += 2; }
	if (set & 0x80) { PC = Pull16(stack); Cycles += 2; }
}

void M6809::Accumulator(int op, uint8_t& r, uint8_t m)
{
	switch (op)
	{
	case 0x0: r = Sub8(r, m, 0); break;
	case 0x1: Sub8(r, m, 0); break;
	case 0x2: r = Sub8(r, m, CC & C); break;
	case 0x4: r = Logic(r & m); break;
	case 0x5: Logic(r & m); break;
	case 0x6: r = Logic(m); break;
	case 0x8: r = Logic(r ^ m); break;
	case 0x9: r = Add8(r, m, CC & C); break;
	case 0xA: r = Logic(r | m); break;
	case 0xB: r = Add8(r, m, 0); break;
	default: break;
	}
}

void M6809::Execute(uint8_t op)
{
	static const int ModeCycles[] = {0, 4, 4, 5}; // 8 bit operand: immediate is 2
	int high = op >> 4, low = op & 15;
	if (op >= 0x80)
	{
		int mode = high & 3;
		auto& r = op & 0x40 ? B : A;
		bool wide = low == 0x3 || low >= 0xC;
		if (!wide)
		{
			if (low == 0x7) // store
			{
				if (!mode)
					return;
				Cycles += ModeCycles[mode];
				Write(Address(mode), Logic(r));
				return;
			}
			Cycles += mode ? ModeCycles[mode] : 2;
			Accumulator(low, r, mode ? Read(Address(mode)) : Fetch());
			return;
		}
		if (low == 0xD && !(op & 0x40)) // BSR, JSR
		{
			uint16_t to;
			if (!mode)
			{
				auto o = static_cast<int8_t>(Fetch());
				to = PC + o;
				Cycles += 7;
			}
			else
			{
				to = Address(mode);
				Cycles += mode == 3 ? 8 : 7;
			}
			Push16(S, PC);
			PC = to;
			return;
		}
		if (low == 0xD || low == 0xF) // STD, STX, STU
		{
			if (!mode)
				return;
			uint16_t v = low == 0xD ? D() : op & 0x40 ? U : X;
			Cycles += ModeCycles[mode] + 1;
			auto a = Address(mode);
			NZ16(v);
			Flag(V, false);
			Write16(a, v);
			return;
		}
		auto m = mode ? Read16(Address(mode)) : Fetch16();
		Cycles += mode ? ModeCycles[mode] + 1 : 3;
		if (low == 0x3) // SUBD, ADDD
		{
			SetD(op & 0x40 ? Add16(D(), m) : Sub16(D(), m));
			Cycles += 1;
		}
		else if (low == 0xC && !(op & 0x40)) // CMPX
		{
			Sub16(X, m);
			Cycles += 1;
		}
		else // LDD, LDX, LDU
		{
			NZ16(m);
			Flag(V, false);
			if (low == 0xC)
				SetD(m);
			else
				(op & 0x40 ? U : X) = m;
		}
		return;
	}
	if (high == 0 || high == 6 || high == 7)
	{
		int mode = high == 0 ? 1 : high == 6 ? 2 : 3;
		auto a = Address(mode);
		if (low == 0xE) // JMP
		{
			PC = a;
			Cycles += mode == 3 ? 4 : 3;
			return;
		}
		Cycles += mode == 3 ? 7 : 6;
		auto v = Modify(low, Read(a));
		if (low != 0xD)
			Write(a, v);
		return;
	}
	if (high == 4 || high == 5)
	{
		auto& r = high == 4 ? A : B;
		r = Modify(low, r);
		Cycles += 2;
		return;
	}
	if (high == 2)
	{
		auto o = static_cast<int8_t>(Fetch());
		if (Condition(low))
			PC += o;
		Cycles += 3;
		return;
	}
	switch (op)
	{
	case 0x10: Page2(Fetch()); break;
	case 0x11: Page3(Fetch()); break;
	case 0x12: Cycles += 2; break;
	case 0x13: Syncing = true; Cycles += 4; break;
	case 0x16: { auto o = Fetch16(); PC += o; Cycles += 5; break; }
	case 0x17: { auto o = Fetch16(); Push16(S, PC); PC += o; Cycles += 9; break; }
	case 0x19: // DAA
	{
		int fix = 0, h = A >> 4, l = A & 15;
		if (l > 9 || CC & H)
			fix |= 0x06;
		if (h > 9 || CC & C || (h > 8 && l > 9))
			fix |= 0x60;
		int r = A + fix;
		Flag(C, CC & C || r & 0x100);
		A = r & 0xFF;
		NZ8(A);
		Flag(V, false);
		Cycles += 2;
		break;
	}
	case 0x1A: CC |= Fetch(); Cycles += 3; break;
	case 0x1C: CC &= Fetch(); Cycles += 3; break;
	case 0x1D: A = B & 0x80 ? 0xFF : 0; NZ16(D()); Cycles += 2; break;
	case 0x1E: { auto p = Fetch(); auto a = RegisterValue(p >> 4), b = RegisterValue(p & 15);
		SetRegister(p >> 4, b); SetRegister(p & 15, a); Cycles += 8; break; }
	case 0x1F: { auto p = Fetch(); SetRegister(p & 15, RegisterValue(p >> 4)); Cycles += 6; break; }
	case 0x30: X = Indexed(); Flag(Z, X == 0); Cycles += 4; break;
	case 0x31: Y = Indexed(); Flag(Z, Y == 0); Cycles += 4; break;
	case 0x32: S = Indexed(); Cycles += 4; break;
	case 0x33: U = Indexed(); Cycles += 4; break;
	case 0x34: Cycles += 5; PushSet(S, U, Fetch()); break;
	case 0x35: Cycles += 5; PullSet(S, U, Fetch()); break;
	case 0x36: Cycles += 5; PushSet(U, S, Fetch()); break;
	case 0x37: Cycles += 5; PullSet(U, S, Fetch()); break;
	case 0x39: PC = Pull16(S); Cycles += 5; break;
	case 0x3A: X += B; Cycles += 3; break;
	case 0x3B: // RTI
		CC = Pull(S);
		Cycles += 6;
		if (CC & E)
		{
			A = Pull(S); B = Pull(S); DP = Pull(S);
			X = Pull16(S); Y = Pull16(S); U = Pull16(S);
			Cycles += 9;
		}
		PC = Pull16(S);
		break;
	case 0x3C: CC &= Fetch(); CC |= E; PushAll(); Waiting = true; Cycles += 20; break;
	case 0x3D: { uint16_t r = A * B; SetD(r); Flag(Z, r == 0); Flag(C, r & 0x80); Cycles += 11; break; }
	case 0x3F: CC |= E; PushAll(); CC |= I | F; PC = Read16(0xFFFA); Cycles += 19; break;
	default: Cycles += 2; break;
	}
}

void M6809::Page2(uint8_t op)
{
	if (op >> 4 == 2)
	{
		auto o = Fetch16();
		Cycles += 5;
		if (Condition(op & 15))
		{
			PC += o;
			Cycles++;
		}
		return;
	}
	if (op == 0x3F)
	{
		CC |= E;
		PushAll();
		PC = Read16(0xFFF4);
		Cycles += 20;
		return;
	}
	if (op < 0x80)
	{
		Cycles += 2;
		return;
	}
	int mode = op >> 4 & 3, low = op & 15;
	auto& r = op & 0x40 ? S : Y; // LDS, STS / LDY, STY
	if (low == 0xF)
	{
		Cycles += mode == 3 ? 7 : 6;
		auto a = Address(mode);
		NZ16(r);
		Flag(V, false);
		Write16(a, r);
		return;
	}
	auto m = mode ? Read16(Address(mode)) : Fetch16();
	Cycles += mode == 0 ? 4 : mode == 3 ? 7 : 6;
	if (low == 0xE)
	{
		r = m;
		NZ16(m);
		Flag(V, false);
	}
	else if (low == 0x3 || low == 0xC)
	{
		Sub16(low == 0x3 ? D() : Y, m);
		Cycles++;
	}
}

void M6809::Page3(uint8_t op)
{
	if (op == 0x3F)
	{
		CC |= E;
		PushAll();
		PC = Read16(0xFFF2);
		Cycles += 20;
		return;
	}
	int mode = op >> 4 & 3, low = op & 15;
	if (op < 0x80 || (low != 0x3 && low != 0xC))
	{
		Cycles += 2;
		return;
	}
	auto m = mode ? Read16(Address(mode)) : Fetch16();
	Sub16(low == 0x3 ? U : S, m);
	Cycles += mode == 0 ? 5 : mode == 3 ? 8 : 7;
}
