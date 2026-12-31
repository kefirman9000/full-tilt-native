#include "pch.h"
#include "machine.h"

#include "gts3.h"
#include "whitestar.h"
#include "wpc.h"
#include "wpc_sound.h"

#include <cstdlib>

namespace
{
	class WpcMachine : public Machine
	{
		struct Boards : WpcBoard
		{
			WpcSoundBoard Speaker;
			bool* Quiet;
			bool HasSound = true;
			void SoundWrite(int port, uint8_t value) override
			{
				if (*Quiet || !HasSound)
					return;
				if (port)
					Speaker.PowerOn();
				else
					Speaker.Command(value);
			}
			uint8_t SoundRead(int port) override { return !HasSound ? port ? 0 : 0xFF : *Quiet ? 0 : Speaker.Reply(port == 1); }
			void SoundRun(int cycles) override
			{
				if (!*Quiet && HasSound)
					Speaker.Run(cycles);
			}
		} B;
		const int Game; // WPC-95: the machine's number; 0: an older one

	public:
		explicit WpcMachine(int game = 0) : Game(game)
		{
			B.Quiet = &Quiet;
			if (game)
			{
				B.Make95(game);
				B.HasSound = false; // TODO its DCS sound board
				BootTime = 36; // it tests its big ROM for half a minute
			}
		}
		bool Load(const std::string& cpu, const std::string&, const std::vector<std::string>& sound) override
		{
			return B.Load(cpu) && (Game || B.Speaker.Load(sound));
		}
		void PowerOn() override { B.PowerOn(); }
		void Run(float seconds) override { B.Run(seconds); }
		void Switch(int number, bool closed) override
		{
			if (number % 10 >= 1 && number % 10 <= 8)
				B.Switch(number, closed);
		}
		void Pulse(int number, double seconds) override { B.Pulse(number, seconds); }
		bool SwitchState(int number) const override { return B.SwitchState(number); }
		void SetOpto(int number) override { B.SetOpto(number); }
		void Coin() override
		{
			B.Cabinet(0, true);
			B.Run(0.08);
			B.Cabinet(0, false);
			B.Run(0.4);
		}
		void FlipperButton(bool left, bool down) override // it closes the lower and the upper flipper's switch
		{
			B.FlipperButton(left ? 3 : 1, down);
			B.FlipperButton(left ? 7 : 5, down);
		}
		bool FlipperUp(const std::string& place) const override
		{
			static const char* const places[] = {"lowerright", "lowerleft", "upperright", "upperleft"};
			for (int k = 0; k < 4; k++)
				if (place == places[k])
					return (B.FlipperCoils() >> (k * 2) & 3) != 0; // power and hold coil
			return false;
		}
		void EndOfStroke(bool left, bool upper, bool closed) override { B.FlipperButton((upper ? 4 : 0) + (left ? 2 : 0), closed); }
		bool Coil(int number) const override { return B.Coil(number); }
		bool CoilNow(int number) const override { return B.CoilNow(number); }
		bool TakeCoil(int number) override { return B.TakeCoil(number); }
		float Lamp(int number) const override { return B.Lamp(number); }
		const uint8_t* Dots() const override { return B.Dots(); }
		uint8_t Peek(int address) const override { return B.Peek(static_cast<uint16_t>(address)); }
		std::vector<uint8_t> SaveRam() const override { return B.SaveRam(); }
		void LoadRam(const std::vector<uint8_t>& ram) override { B.LoadRam(ram); }
		std::vector<float>& Sound() override { return B.Speaker.Out; }
		void SetRate(int rate) override { B.Speaker.SetRate(rate); }
		void RestartSound() override
		{
			if (B.HasSound)
				B.Speaker.PowerOn();
		}
	};

	// Gottlieb System 3 (1989-96), dot matrix generation. Switches and lamps by PinMAME's numbers: column * 10 + row
	class Gts3Machine : public Machine
	{
		Gts3Board B;
		bool Left = false, Right = false;

	public:
		Gts3Machine()
		{
			LastCoil = 32;
			LastSwitch = 117;
			StartSwitch = 4;
			TiltSwitch = -7;
			CoinsAPlayer = 2;
			BootTime = 8;
		}
		bool Load(const std::string& cpu, const std::string& display, const std::vector<std::string>& sound) override
		{
			return B.Load(cpu, display, sound);
		}
		void PowerOn() override { B.PowerOn(); }
		void Run(float seconds) override
		{
			B.Quiet = Quiet;
			B.Run(seconds);
		}
		void Switch(int number, bool closed) override { B.Switch(number, closed); }
		void Pulse(int number, double seconds) override { B.Pulse(number, seconds); }
		bool SwitchState(int number) const override { return B.SwitchState(number); }
		void Coin() override
		{
			B.Pulse(1, 0.06); // coin 1
			B.Quiet = Quiet;
			B.Run(0.3);
		}
		void FlipperButton(bool left, bool down) override
		{
			(left ? Left : Right) = down;
			B.Switch(left ? 81 : 82, down); // FLIP8182: the buttons are switches too
		}
		bool FlipperUp(const std::string& place) const override
		{
			// the flippers are wired to their buttons, with power while relay Q (solenoid 32) is on
			bool left = place.find("left") != std::string::npos;
			return B.GameOn() && (left ? Left : Right);
		}
		void EndOfStroke(bool, bool, bool) override {} // no end of stroke switches on System 3
		bool Coil(int number) const override { return B.Coil(number); }
		bool CoilNow(int number) const override { return B.CoilNow(number); }
		bool TakeCoil(int number) override { return B.TakeCoil(number); }
		float Lamp(int number) const override { return B.Lamp(number); }
		const uint8_t* Dots() const override { return B.Dots(); }
		uint8_t Peek(int address) const override { return B.Peek(static_cast<uint16_t>(address)); }
		std::vector<uint8_t> SaveRam() const override { return B.SaveRam(); }
		void LoadRam(const std::vector<uint8_t>& ram) override { B.LoadRam(ram); }
		std::vector<float>& Sound() override { return B.Speaker.Out; }
		void SetRate(int rate) override { B.Speaker.SetRate(rate); }
		void RestartSound() override {} // its programs never stop; they run with the game's
	};

	class WhitestarMachine : public Machine
	{
		WhitestarBoard B;

	public:
		WhitestarMachine()
		{
			LastCoil = 32;
			LastSwitch = 64;
			StartSwitch = 54;
			TiltSwitch = 56;
			CoinsAPlayer = 4;
			BootTime = 12;
		}
		bool Load(const std::string& cpu, const std::string& display, const std::vector<std::string>& sound) override
		{
			return B.Load(cpu, display) && B.Speaker.Load(sound);
		}
		void PowerOn() override { B.PowerOn(); }
		void Run(float seconds) override
		{
			B.Quiet = Quiet;
			B.Run(seconds);
		}
		void Switch(int number, bool closed) override { B.Switch(number, closed); }
		void Pulse(int number, double seconds) override { B.Pulse(number, seconds); }
		bool SwitchState(int number) const override { return B.SwitchState(number); }
		void Coin() override
		{
			B.Pulse(6, 0.06);
			B.Quiet = Quiet;
			B.Run(0.3);
		}
		void FlipperButton(bool left, bool down) override
		{
			B.Dedicated(left ? 0 : 2, down);
			if (!left)
				B.Dedicated(4, down); // the upper right one has a contact of its own
		}
		bool FlipperUp(const std::string& place) const override
		{
			auto number = place.compare(0, 4, "coil") == 0 ? std::atoi(place.c_str() + 4) : 0;
			return number >= 1 && number <= 32 && B.Coil(number);
		}
		void EndOfStroke(bool left, bool upper, bool closed) override
		{
			if (!upper)
				B.Dedicated(left ? 1 : 3, closed);
		}
		bool Coil(int number) const override { return B.Coil(number); }
		bool CoilNow(int number) const override { return B.CoilNow(number); }
		bool TakeCoil(int number) override { return B.TakeCoil(number); }
		float Lamp(int number) const override { return B.Lamp(number); }
		const uint8_t* Dots() const override { return B.Dots(); }
		uint8_t Peek(int address) const override { return B.Peek(static_cast<uint16_t>(address)); }
		std::vector<uint8_t> SaveRam() const override { return B.SaveRam(); }
		void LoadRam(const std::vector<uint8_t>& ram) override { B.LoadRam(ram); }
		std::vector<float>& Sound() override { return B.Speaker.Out; }
		void SetRate(int rate) override { B.Speaker.SetRate(rate); }
		void RestartSound() override {} // its program never stops; it runs with the others
	};
}

std::unique_ptr<Machine> Machine::Make(const std::string& board)
{
	if (board == "wpc")
		return std::unique_ptr<Machine>(new WpcMachine());
	if (board.compare(0, 6, "wpc95:") == 0) // wpc95:559, with the machine's number
		return std::unique_ptr<Machine>(new WpcMachine(std::atoi(board.c_str() + 6)));
	if (board == "whitestar")
		return std::unique_ptr<Machine>(new WhitestarMachine());
	if (board == "gts3")
		return std::unique_ptr<Machine>(new Gts3Machine());
	return nullptr;
}
