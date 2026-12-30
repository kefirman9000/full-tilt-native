#pragma once

#include <cstdint>

// Motorola 6809 processor, as on the WPC pinball machines' CPU and sound boards. The board gives it its memory.
class M6809
{
public:
	virtual ~M6809() = default;

	void Reset();
	int Step(); // one instruction (or interrupt entry); returns its cycles

	bool IrqLine = false, FirqLine = false; // held by the board until acknowledged
	uint16_t PC = 0;

protected:
	virtual uint8_t Read(uint16_t address) = 0;
	virtual void Write(uint16_t address, uint8_t value) = 0;

private:
	enum : uint8_t { C = 1, V = 2, Z = 4, N = 8, I = 16, H = 32, F = 64, E = 128 };

	uint8_t A = 0, B = 0, DP = 0, CC = 0;
	uint16_t X = 0, Y = 0, U = 0, S = 0;
	int Cycles = 0;
	bool Syncing = false, Waiting = false;

	uint16_t D() const { return static_cast<uint16_t>(A << 8 | B); }
	void SetD(uint16_t v) { A = v >> 8; B = v & 0xFF; }
	uint16_t Read16(uint16_t a) { uint16_t h = Read(a); return static_cast<uint16_t>(h << 8 | Read(a + 1)); }
	void Write16(uint16_t a, uint16_t v) { Write(a, v >> 8); Write(a + 1, v & 0xFF); }
	uint8_t Fetch() { return Read(PC++); }
	uint16_t Fetch16() { auto v = Read16(PC); PC += 2; return v; }
	void Push(uint16_t& stack, uint8_t v) { Write(--stack, v); }
	void Push16(uint16_t& stack, uint16_t v) { Push(stack, v & 0xFF); Push(stack, v >> 8); }
	uint8_t Pull(uint16_t& stack) { return Read(stack++); }
	uint16_t Pull16(uint16_t& stack) { uint16_t h = Pull(stack); return static_cast<uint16_t>(h << 8 | Pull(stack)); }

	void Flag(uint8_t f, bool on) { CC = on ? CC | f : CC & ~f; }
	void NZ8(uint8_t v) { Flag(N, v & 0x80); Flag(Z, v == 0); }
	void NZ16(uint16_t v) { Flag(N, v & 0x8000); Flag(Z, v == 0); }

	uint16_t Indexed();
	uint16_t Address(int mode); // 1 direct, 2 indexed, 3 extended
	void PushAll();
	void Interrupt(uint16_t vector, bool whole, uint8_t mask);
	void PushSet(uint16_t& stack, uint16_t other, uint8_t set);
	void PullSet(uint16_t& stack, uint16_t& other, uint8_t set);
	uint16_t RegisterValue(int n) const;
	void SetRegister(int n, uint16_t v);

	uint8_t Add8(uint8_t a, uint8_t b, int carry);
	uint8_t Sub8(uint8_t a, uint8_t b, int carry);
	uint16_t Add16(uint16_t a, uint16_t b);
	uint16_t Sub16(uint16_t a, uint16_t b);
	uint8_t Logic(uint8_t v) { NZ8(v); Flag(V, false); return v; }
	uint8_t Modify(int op, uint8_t v);
	bool Condition(int n) const;
	void Accumulator(int op, uint8_t& r, uint8_t operand);
	void Execute(uint8_t op);
	void Page2(uint8_t op);
	void Page3(uint8_t op);
};
