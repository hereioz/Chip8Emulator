#include <cstdio>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "Chip8.h"
#include <cstdlib>

static int g_instructionsPerFrame = 11;                  // ~660 per second
constexpr uint64_t kFrameNs = 1'000'000'000ull / 60;    // 1/60 s in ns
constexpr int   kSampleRate = 44100;
constexpr int   kSamplesPerFrame = kSampleRate / 60;    // 735
constexpr int   kBeepHz = 440;                          // note A
constexpr float kVolume = 0.1f;                         // 10%

// slides an H right one pixel every 3 frames
static const uint8_t kTestRom[] =
{
	0xA2, 0x18,   // 200: I = 0x218
	0x60, 0x00,   // 202: V0 = 0
	0x61, 0x0C,   // 204: V1 = 12
	0xD0, 0x15,   // 206: draw H
	0x62, 0x03,   // 208: V2 = 3
	0xF2, 0x15,   // 20A: delay = V2
	0xF2, 0x07,   // 20C: V2 = delay
	0x32, 0x00,   // 20E: skip if V2 == 0
	0x12, 0x0C,   // 210: jump 20C
	0xD0, 0x15,   // 212: erase H
	0x70, 0x01,   // 214: V0 += 1
	0x12, 0x06,   // 216: jump 206

	0x90, 0x90, 0xF0, 0x90, 0x90, // 218: H
};

// square wave, phase carries over between calls so the wave doesn't restart every frame
static void MakeBeep(float* out, int count, float& phase)
{
	for (int i = 0; i < count; i++)
	{
		out[i] = (phase < 0.5f) ? kVolume : -kVolume; // first half high, second half low
		phase += float(kBeepHz) / kSampleRate;         // float, or 440 / 44100 = 0
		if (phase >= 1.0f)
			phase -= 1.0f;
	}
}

// CHIP-8 keypad -> PC keys
//   1 2 3 C        1 2 3 4
//   4 5 6 D   ->   Q W E R
//   7 8 9 E        A S D F
//   A 0 B F        Z X C V
static int MapKey(SDL_Scancode sc)
{
	switch (sc)
	{
	case SDL_SCANCODE_1: return 0x1;
	case SDL_SCANCODE_2: return 0x2;
	case SDL_SCANCODE_3: return 0x3;
	case SDL_SCANCODE_4: return 0xC;
	case SDL_SCANCODE_Q: return 0x4;
	case SDL_SCANCODE_W: return 0x5;
	case SDL_SCANCODE_E: return 0x6;
	case SDL_SCANCODE_R: return 0xD;
	case SDL_SCANCODE_A: return 0x7;
	case SDL_SCANCODE_S: return 0x8;
	case SDL_SCANCODE_D: return 0x9;
	case SDL_SCANCODE_F: return 0xE;
	case SDL_SCANCODE_Z: return 0xA;
	case SDL_SCANCODE_X: return 0x0;
	case SDL_SCANCODE_C: return 0xB;
	case SDL_SCANCODE_V: return 0xF;
	default:             return -1;  // not a CHIP-8 key
	}
}

static Chip8 g_chip;

constexpr int kScale = 10;   // one CHIP-8 pixel = 10x10 screen pixels

int main(int argc, char** argv)
{
	g_chip.Reset();
	// after the ROM: "modern", "octo", or a number = instructions per frame
	for (int i = 2; i < argc; i++)
	{
		if (std::strcmp(argv[i], "modern") == 0)
			g_chip.quirks = kQuirksModern;
		else if (std::strcmp(argv[i], "octo") == 0)
			g_chip.quirks = kQuirksOcto;
		else if (std::atoi(argv[i]) > 0)
			g_instructionsPerFrame = std::atoi(argv[i]);
		else
			std::printf("Unknown option: %s\n", argv[i]);
	}
	std::printf("Speed: %d instructions per frame, display wait %s\n", g_instructionsPerFrame, g_chip.quirks.displayWait ? "on" : "off");

	// load before SDL so a bad path fails without opening a window
	if (argc > 1)
	{
		if (!g_chip.LoadRom(argv[1]))
		{
			std::printf("Could not load ROM: %s\n", argv[1]);
			return 1;
		}
		std::printf("Loaded ROM: %s\n", argv[1]);
	}
	else
	{
		std::printf("No ROM given, running the built-in test program.\n");
		g_chip.LoadBytes(kTestRom, sizeof(kTestRom));
	}

	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO))
	{
		std::printf("SDL_Init failed: %s\n", SDL_GetError());
		return 1;
	}

	SDL_Window* window = nullptr;
	SDL_Renderer* renderer = nullptr;
	if (!SDL_CreateWindowAndRenderer("CHIP-8", 64 * kScale, 32 * kScale, 0, &window, &renderer))
	{
		std::printf("Window failed: %s\n", SDL_GetError());
		SDL_Quit();
		return 1;
	}

	// 64x32 texture stretched to the window, NEAREST keeps pixels sharp
	SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 64, 32);
	SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

	SDL_AudioSpec spec{ SDL_AUDIO_F32, 1, kSampleRate };   // mono float samples
	SDL_AudioStream* audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
	if (audio)
		SDL_ResumeAudioStreamDevice(audio);  // devices start paused
	else
		std::printf("No sound: %s\n", SDL_GetError());  // keep running silent

	float phase = 0.0f;
	uint64_t nextFrame = SDL_GetTicksNS();
	bool running = true;

	while (running)
	{
		// input
		SDL_Event e;
		while (SDL_PollEvent(&e))
		{
			if (e.type == SDL_EVENT_QUIT)
				running = false;
			else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP)
			{
				if (e.key.scancode == SDL_SCANCODE_ESCAPE)
					running = false;

				int k = MapKey(e.key.scancode);
				if (k != -1)
				{
					bool down = (e.type == SDL_EVENT_KEY_DOWN);
					g_chip.keys[k] = down;
				}
			}
		}

		// cpu burst, then timers once per frame
		for (int i = 0; i < g_instructionsPerFrame; i++)
			g_chip.Step();

		g_chip.TickTimers();

		// sound
		if (audio)
		{
			if (g_chip.soundTimer > 0)
			{
				// ~2 frames queued: no gaps, but stops quickly
				while (SDL_GetAudioStreamQueued(audio) < 2 * kSamplesPerFrame * (int)sizeof(float))
				{
					float samples[kSamplesPerFrame];
					MakeBeep(samples, kSamplesPerFrame, phase);
					SDL_PutAudioStreamData(audio, samples, sizeof(samples));
				}
			}
			else
				SDL_ClearAudioStream(audio);   // drop what's queued, silent now
		}

		// draw
		uint32_t pixels[64 * 32];
		for (int i = 0; i < 64 * 32; i++)
			pixels[i] = g_chip.display[i] ? 0xFFFFFFFF : 0xFF000000;

		SDL_UpdateTexture(texture, nullptr, pixels, 64 * sizeof(uint32_t));
		SDL_RenderClear(renderer);
		SDL_RenderTexture(renderer, texture, nullptr, nullptr);
		SDL_RenderPresent(renderer);

		// wait for the next frame, fixed schedule so errors don't add up
		nextFrame += kFrameNs;
		uint64_t now = SDL_GetTicksNS();
		if (now < nextFrame)
			SDL_DelayNS(nextFrame - now);
		else if (now - nextFrame > kFrameNs * 5)
			nextFrame = now;   // too far behind (debugger pause): resync instead of catching up
	}

	SDL_DestroyAudioStream(audio);
	SDL_DestroyTexture(texture);
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}
