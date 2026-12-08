#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include <random>

// built-in digits 0-F, 4x5 pixels each, left nibble only
constexpr uint16_t kFontAddress = 0x050;
constexpr uint8_t  kFont[16 * 5] =
{
	0xF0, 0x90, 0x90, 0x90, 0xF0, // 0
	0x20, 0x60, 0x20, 0x20, 0x70, // 1
	0xF0, 0x10, 0xF0, 0x80, 0xF0, // 2
	0xF0, 0x10, 0xF0, 0x10, 0xF0, // 3
	0x90, 0x90, 0xF0, 0x10, 0x10, // 4
	0xF0, 0x80, 0xF0, 0x10, 0xF0, // 5
	0xF0, 0x80, 0xF0, 0x90, 0xF0, // 6
	0xF0, 0x10, 0x20, 0x40, 0x40, // 7
	0xF0, 0x90, 0xF0, 0x90, 0xF0, // 8
	0xF0, 0x90, 0xF0, 0x10, 0xF0, // 9
	0xF0, 0x90, 0xF0, 0x90, 0x90, // A
	0xE0, 0x90, 0xE0, 0x90, 0xE0, // B
	0xF0, 0x80, 0x80, 0x80, 0xF0, // C
	0xE0, 0x90, 0x90, 0x90, 0xE0, // D
	0xF0, 0x80, 0xF0, 0x80, 0xF0, // E
	0xF0, 0x80, 0xF0, 0x80, 0x80, // F
};

// outside Chip8: Reset() memsets the struct, a zeroed mt19937 only returns 0
inline uint8_t RandomByte()
{
	static std::mt19937 rng{ std::random_device{}() };
	return static_cast<uint8_t>(rng() & 0xFF);
}

// defaults = original 1977 CHIP-8
struct Quirks
{
	bool vfReset = true;      // 8XY1/2/3 also clear VF
	bool shiftVY = true;      // 8XY6/E shift VY, off = shift VX
	bool memoryIncI = true;   // FX55/65 move I past the bytes, off = I unchanged
	bool jumpVX = false;      // BNNN uses V0, on = BXNN uses VX
	bool displayWait = true;  // max one sprite per frame
	bool clipping = true;     // sprites cut off at the edge, off = wrap
};

constexpr Quirks kQuirksModern = { false, false, false, true, false, true };  // SUPER-CHIP
constexpr Quirks kQuirksOcto = { false, true, true, false, false, false };    // Octo / CHIP-8 Archive games

struct Chip8
{
	Quirks   quirks;          // settings, kept by Reset()
	uint8_t  memory[4096];
	uint8_t  V[16];           // VF doubles as the flag register
	uint16_t I;               // address register
	uint16_t pc;              // address of the next instruction
	uint16_t stack[16];       // return addresses
	uint8_t  sp;              // entries on the stack
	uint8_t  delayTimer;      // counts down at 60 Hz
	uint8_t  soundTimer;      // beeps while > 0
	bool     display[64 * 32];
	bool     keys[16];        // held keys 0x0-0xF
	int8_t   waitKey;         // FX0A key waiting for release, -1 = none
	bool     vblank;          // set each frame, DXYN uses it up

	void Reset()
	{
		Quirks keep = quirks;                // settings survive the memset
		std::memset(this, 0, sizeof(*this));
		quirks = keep;
		pc = 0x200;                          // programs start here
		waitKey = -1;
		std::memcpy(memory + kFontAddress, kFont, sizeof(kFont));
	}

	uint16_t Fetch()
	{
		uint16_t addr = pc & 0xFFF;          // skips and pc -= 2 can leave 0..0xFFF
		uint16_t op = (memory[addr] << 8) | memory[(addr + 1) & 0xFFF]; // big-endian
		pc = (addr + 2) & 0xFFF;             // advance before executing, jumps overwrite it
		return op;
	}

	bool LoadBytes(const uint8_t* data, size_t size)
	{
		if (size > sizeof(memory) - 0x200)   // won't fit between 0x200 and the end
			return false;
		std::memcpy(memory + 0x200, data, size);
		return true;
	}

	bool LoadRom(const char* path)
	{
		std::ifstream f(path, std::ios::binary); // text mode turns 0x0D 0x0A into 0x0A
		if (!f)
			return false;
		std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
		return LoadBytes(bytes.data(), bytes.size());
	}

	void Step()
	{
		uint16_t op = Fetch();

		uint8_t  x = (op & 0x0F00) >> 8;
		uint8_t  y = (op & 0x00F0) >> 4;
		uint8_t  n = op & 0x000F;
		uint8_t  nn = op & 0x00FF;
		uint16_t nnn = op & 0x0FFF;

		switch (op >> 12)
		{
		case 0x0:
			if (op == 0x00E0)                // 00E0: clear screen
				std::memset(display, 0, sizeof(display));
			else if (op == 0x00EE)           // 00EE: return
			{
				if (sp == 0)
				{
					std::printf("Stack underflow: 00EE with nothing to return to, at %03X\n", pc - 2);
					break;
				}
				sp--;
				pc = stack[sp];
			}
			else
				Unknown(op);
			break;
		case 0x1:                            // 1NNN: jump
			pc = nnn;
			break;
		case 0x2:                            // 2NNN: call
			if (sp == 16)
			{
				std::printf("Stack overflow: more than 16 nested calls, at %03X\n", pc - 2);
				break;
			}
			stack[sp] = pc;                  // pc already points past the call
			sp++;
			pc = nnn;
			break;
		case 0x3:                            // 3XNN: skip if VX == NN
			if (V[x] == nn)
				pc += 2;
			break;
		case 0x4:                            // 4XNN: skip if VX != NN
			if (V[x] != nn)
				pc += 2;
			break;
		case 0x5:                            // 5XY0: skip if VX == VY
			if (V[x] == V[y])
				pc += 2;
			break;
		case 0x6:                            // 6XNN: VX = NN
			V[x] = nn;
			break;
		case 0x7:                            // 7XNN: VX += NN, no carry flag
			V[x] += nn;
			break;
		case 0x8:
		{
			// copy first: VX or VY may be VF, which the flag overwrites
			uint8_t vx = V[x];
			uint8_t vy = V[y];
			switch (n)
			{
			case 0x0:                        // 8XY0: VX = VY
				V[x] = vy;
				break;
			case 0x1:                        // 8XY1: VX |= VY
				V[x] = vx | vy;
				if (quirks.vfReset)
					V[0xF] = 0;
				break;
			case 0x2:                        // 8XY2: VX &= VY
				V[x] = vx & vy;
				if (quirks.vfReset)
					V[0xF] = 0;
				break;
			case 0x3:                        // 8XY3: VX ^= VY
				V[x] = vx ^ vy;
				if (quirks.vfReset)
					V[0xF] = 0;
				break;
			case 0x4:                        // 8XY4: VX += VY, VF = carry
			{
				int sum = vx + vy;
				V[x] = static_cast<uint8_t>(sum);
				V[0xF] = (sum > 255) ? 1 : 0;
				break;
			}
			case 0x5:                        // 8XY5: VX -= VY, VF = 1 means no borrow
				V[x] = static_cast<uint8_t>(vx - vy);
				V[0xF] = (vx >= vy) ? 1 : 0;
				break;
			case 0x6:                        // 8XY6: shift right, VF = bit shifted out
			{
				uint8_t src = quirks.shiftVY ? vy : vx;
				V[x] = src >> 1;
				V[0xF] = src & 0x01;
				break;
			}
			case 0x7:                        // 8XY7: VX = VY - VX, VF = 1 means no borrow
				V[x] = static_cast<uint8_t>(vy - vx);
				V[0xF] = (vy >= vx) ? 1 : 0;
				break;
			case 0xE:                        // 8XYE: shift left, VF = bit shifted out
			{
				uint8_t src = quirks.shiftVY ? vy : vx;
				V[x] = static_cast<uint8_t>(src << 1);
				V[0xF] = (src >> 7) & 0x01;
				break;
			}
			default:
				Unknown(op);
				break;
			}
			break;
		}
		case 0x9:                            // 9XY0: skip if VX != VY
			if (V[x] != V[y])
				pc += 2;
			break;
		case 0xA:                            // ANNN: I = NNN
			I = nnn;
			break;
		case 0xB:                            // BNNN: jump to NNN + V0, or BXNN with jumpVX
			if (quirks.jumpVX)
				pc = (nnn + V[x]) & 0xFFF;
			else
				pc = (nnn + V[0]) & 0xFFF;
			break;
		case 0xC:                            // CXNN: VX = random & NN
			V[x] = RandomByte() & nn;
			break;
		case 0xD:                            // DXYN: draw N rows from I at (VX, VY)
			if (quirks.displayWait && !vblank)
			{
				pc -= 2;                     // retry next frame
				break;
			}
			vblank = false;
			Draw(V[x], V[y], n);
			break;
		case 0xE:
			if (nn == 0x9E)                  // EX9E: skip if key VX held
			{
				if (keys[V[x] & 0x0F])
					pc += 2;
			}
			else if (nn == 0xA1)             // EXA1: skip if key VX not held
			{
				if (!keys[V[x] & 0x0F])
					pc += 2;
			}
			else
				Unknown(op);
			break;
		case 0xF:
			switch (nn)
			{
			case 0x07:                       // FX07: VX = delay timer
				V[x] = delayTimer;
				break;
			case 0x0A:                       // FX0A: wait for press and release, retrying via pc -= 2
				if (waitKey == -1)
				{
					for (int k = 0; k < 16; k++)
					{
						if (keys[k])
						{
							waitKey = static_cast<int8_t>(k);
							break;
						}
					}
					pc -= 2;
				}
				else if (keys[waitKey])      // still held
				{
					pc -= 2;
				}
				else                         // released
				{
					V[x] = static_cast<uint8_t>(waitKey);
					waitKey = -1;
				}
				break;
			case 0x15:                       // FX15: delay timer = VX
				delayTimer = V[x];
				break;
			case 0x18:                       // FX18: sound timer = VX
				soundTimer = V[x];
				break;
			case 0x1E:                       // FX1E: I += VX
				I = (I + V[x]) & 0xFFF;
				break;
			case 0x29:                       // FX29: I = font sprite for digit VX
				I = kFontAddress + (V[x] & 0x0F) * 5;
				break;
			case 0x33:                       // FX33: VX as 3 decimal digits at I
			{
				uint8_t value = V[x];
				memory[I & 0xFFF] = value / 100;
				memory[(I + 1) & 0xFFF] = (value / 10) % 10;
				memory[(I + 2) & 0xFFF] = value % 10;
				break;
			}
			case 0x55:                       // FX55: store V0..VX at I
				for (int i = 0; i <= x; i++)
					memory[(I + i) & 0xFFF] = V[i];
				if (quirks.memoryIncI)
					I = (I + x + 1) & 0xFFF;
				break;
			case 0x65:                       // FX65: load V0..VX from I
				for (int i = 0; i <= x; i++)
					V[i] = memory[(I + i) & 0xFFF];
				if (quirks.memoryIncI)
					I = (I + x + 1) & 0xFFF;
				break;
			default:
				Unknown(op);
				break;
			}
			break;
		default:
			Unknown(op);
			break;
		}

	}

	void Draw(uint8_t vx, uint8_t vy, uint8_t height)
	{
		// start position wraps, the sprite itself clips (or wraps without clipping)
		int startX = vx % 64;
		int startY = vy % 32;
		V[0xF] = 0;

		for (int row = 0; row < height; row++)
		{
			int py = startY + row;
			if (py >= 32)
			{
				if (quirks.clipping)
					break;
				py %= 32;
			}
			uint8_t bits = memory[(I + row) & 0xFFF]; // one byte = one row, MSB = leftmost

			for (int col = 0; col < 8; col++)
			{
				int px = startX + col;
				if (px >= 64)
				{
					if (quirks.clipping)
						break;
					px %= 64;
				}

				if (bits & (0x80 >> col))
				{
					bool& pixel = display[py * 64 + px];
					if (pixel)
						V[0xF] = 1;          // collision
					pixel = !pixel;          // XOR: drawing twice erases
				}
			}
		}
	}

	// once per frame, 60 Hz
	void TickTimers()
	{
		if (delayTimer > 0)
			delayTimer--;
		if (soundTimer > 0)
			soundTimer--;
		vblank = true;
	}

	void Unknown(uint16_t op)
	{
		std::printf("Unknown opcode %04X at %03X\n", op, pc - 2);
	}
};
