#pragma once

#include <cstdint>

// The 65C02 processor (CMOS 6502 with the Rockwell bit instructions RMB / SMB / BBR / BBS), as on Gottlieb's System 3
// boards (game CPU, display CPU). The board gives it its memory.
class M65C02
{
public:
	virtual ~M65C02() = default;

	void Reset();
	int Step(); // one instruction (or interrupt entry); returns its cycles

	bool IrqLine = false; // held by the board
	void Nmi() { NmiPending = true; } // an edge on the NMI line
	uint16_t PC = 0;
	uint8_t A = 0, X = 0, Y = 0, S = 0xFD, P = 0x24;

protected:
	virtual uint8_t Read(uint16_t address) = 0;
	virtual void Write(uint16_t address, uint8_t value) = 0;

private:
	enum : uint8_t { C = 1, Z = 2, I = 4, D = 8, B = 16, U = 32, V = 64, N = 128 };
	bool NmiPending = false, Waiting = false, Stopped = false;
	int Extra = 0; // cycles a page crossing or a decimal operation added

	uint8_t Fetch() { return Read(PC++); }
	uint16_t Fetch16() { uint16_t lo = Fetch(); return static_cast<uint16_t>(lo | Fetch() << 8); }
	uint16_t Read16(uint16_t a) { uint16_t lo = Read(a); return static_cast<uint16_t>(lo | Read(static_cast<uint16_t>(a + 1)) << 8); }
	uint16_t ReadZp16(uint8_t a) { uint16_t lo = Read(a); return static_cast<uint16_t>(lo | Read(static_cast<uint8_t>(a + 1)) << 8); }
	void Push(uint8_t v) { Write(static_cast<uint16_t>(0x100 | S--), v); }
	uint8_t Pull() { return Read(static_cast<uint16_t>(0x100 | ++S)); }
	void Flag(uint8_t f, bool on) { P = on ? P | f : P & ~f; }
	uint8_t NZ(uint8_t v) { Flag(N, v & 0x80); Flag(Z, v == 0); return v; }
	void Interrupt(uint16_t vector, bool brk);

	uint16_t Indexed(uint16_t base, uint8_t index, bool always); // + a cycle on a page crossing (or always)
	void Adc(uint8_t v);
	void Sbc(uint8_t v);
	void Compare(uint8_t r, uint8_t v) { Flag(C, r >= v); NZ(static_cast<uint8_t>(r - v)); }
	void Branch(bool taken);
};
