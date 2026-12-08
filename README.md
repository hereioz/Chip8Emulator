# CHIP-8 Emulator

A CHIP-8 interpreter in C++20 and SDL3 that implements the complete original instruction set, beeps, and can switch quirks to run original, SUPER-CHIP and Octo-era games.

![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)
![SDL3](https://img.shields.io/badge/SDL-3-informational.svg)
![Platform: Windows](https://img.shields.io/badge/platform-Windows-lightgrey.svg)

| br8kout | Super Pong | Cave Explorer |
|:---:|:---:|:---:|
| ![br8kout](docs/br8kout.png) | ![Super Pong](docs/superpong.png) | ![Cave Explorer](docs/caveexplorer.png) |

<sub>Frames captured from the emulator's 64×32 display at the window's 10× scale.</sub>

## Contents

- [Overview](#overview)
- [Quick start](#quick-start)
- [Usage](#usage)
- [How it works](#how-it-works)
- [Quirks](#quirks)
- [Testing](#testing)
- [Project structure](#project-structure)
- [Limitations](#limitations)
- [License](#license)

## Overview

CHIP-8 is a small virtual machine from 1977: 4 KB of memory, sixteen 8-bit registers, a 64×32 monochrome screen, a 16-key hex keypad and 35 two-byte instructions. It was designed so hobbyists could write games without touching machine code, which makes it the classic first emulator project.

This emulator is a compact implementation: the whole machine is a single struct in [`Chip8.h`](Chip8/Chip8/Chip8.h), and the window, input, sound and timing live in [`main.cpp`](Chip8/Chip8/main.cpp).

**Features**

- **Complete instruction set.** Every CHIP-8 instruction except `0NNN`, which called native COSMAC VIP machine code and is unused by CHIP-8 games. Verified with the Timendus test suite (opcode, flags, quirks and beep tests).
- **Switchable quirks.** Six behaviours that differ between CHIP-8 versions are on/off settings, with presets for the original 1977 machine, SUPER-CHIP and Octo.
- **Accurate timing.** 60 Hz frames on a fixed schedule, an instruction count per frame you can change, and delay and sound timers that count down once per frame regardless of CPU speed.
- **Sound.** A 440 Hz square wave plays while the sound timer is above zero. It's streamed through SDL3 with about two frames of buffer, so it starts and stops crisply.
- **Display wait.** DXYN can be limited to one sprite per frame, as on the original COSMAC VIP.
- **Built-in demo.** Run it without a ROM and a small built-in program slides an "H" across the screen.

## Quick start

**Prerequisites**

- Windows 10/11, x64
- Visual Studio 2022 with the **Desktop development with C++** workload (MSVC v143)
- [vcpkg](https://learn.microsoft.com/vcpkg/) integrated with MSBuild. Visual Studio 2022 17.6+ ships it as an optional component; a standalone install needs `vcpkg integrate install`.

**Build and run**

1. Clone the repository:
   ```powershell
   git clone https://github.com/hereioz/Chip8Emulator.git
   ```
2. Open `Chip8/Chip8.sln` in Visual Studio 2022.
3. Choose **x64**, then press **F5**. On the first build, vcpkg reads [`vcpkg.json`](Chip8/vcpkg.json) and builds SDL3 as a static library, which takes a few minutes once. After that, builds are fast.

With no ROM given, the window shows the built-in sliding "H" demo.

> [!TIP]
> To run a ROM from Visual Studio, set **Project → Properties → Debugging → Command Arguments** to, for example, `roms\games\br8kout.ch8 octo 7`. Paths are relative to the project folder (`Chip8/Chip8/`), which is the default working directory when debugging.

## Usage

```text
Chip8.exe [rom.ch8] [options...]
```

Options come after the ROM, in any order:

| Option | Effect |
|---|---|
| *(none)* | Original 1977 CHIP-8 quirks, 11 instructions per frame (~660 per second) |
| `modern` | SUPER-CHIP quirks, as most modern CHIP-8 games expect |
| `octo` | Octo quirks, for games made with Octo, such as the CHIP-8 Archive |
| any number, e.g. `30` | Instructions per frame (speed) |

Anything else prints `Unknown option: ...` and is ignored. At startup the console shows the settings in use:

```text
> Chip8.exe roms\games\superpong.ch8 octo 30
Speed: 30 instructions per frame, display wait off
Loaded ROM: roms\games\superpong.ch8
```

### Controls

The 4×4 CHIP-8 keypad maps to the left side of the keyboard by **physical position** (scancodes), so it works the same on any keyboard layout:

```text
CHIP-8 keypad       PC keyboard
1 2 3 C             1 2 3 4
4 5 6 D      ->     Q W E R
7 8 9 E             A S D F
A 0 B F             Z X C V
```

**Esc** or closing the window quits.

### Included games

Four games from the [CHIP-8 Archive](https://github.com/JohnEarnest/chip8Archive) (CC0) are in [`roms/games`](Chip8/Chip8/roms/games), each with the settings its author tested:

| Game | Command arguments |
|---|---|
| br8kout | `roms\games\br8kout.ch8 octo 7` |
| Flight Runner | `roms\games\flightrunner.ch8 octo 15` |
| Super Pong | `roms\games\superpong.ch8 octo 30` |
| Cave Explorer | `roms\games\caveexplorer.ch8 octo 20` |

For other Archive games, the right settings are in its [`programs.json`](https://github.com/JohnEarnest/chip8Archive/blob/master/programs.json): `tickrate` is the instructions-per-frame number, and the games expect `octo`.

## How it works

### Architecture

The emulator has two halves. `Chip8` is the machine itself: it only knows about memory, registers and opcodes. `main.cpp` is the host: it owns the window, keyboard, speaker and clock, and connects them to the machine through a handful of fields and methods.

```mermaid
flowchart LR
    subgraph Host["main.cpp (host)"]
        ARGS["Command line<br/>ROM + options"]
        INPUT["SDL events<br/>MapKey()"]
        LOOP["Frame loop<br/>60 Hz"]
        AUDIO["SDL audio stream<br/>MakeBeep()"]
        VIDEO["SDL texture<br/>64x32 to 640x320"]
    end
    subgraph Machine["Chip8.h (machine)"]
        CPU["Step()<br/>fetch, decode, execute"]
        STATE[("memory, V0-VF, I, pc,<br/>stack, timers")]
        DISP[("display[64*32]")]
        KEYS[("keys[16]")]
        Q["Quirks"]
    end
    ARGS -->|LoadRom, quirks| STATE
    INPUT -->|key down/up| KEYS
    LOOP -->|"Step() x N, TickTimers()"| CPU
    CPU --> STATE
    CPU -->|"Draw()"| DISP
    Q -.->|changes behaviour| CPU
    DISP -->|pixels| VIDEO
    STATE -->|soundTimer| AUDIO
```

1. **Command line.** `main` parses the options into `quirks` and the instruction count, then calls `LoadRom()`, which copies the file to address `0x200`. This happens before SDL starts, so a bad path fails without opening a window.
2. **Input.** SDL key events go through `MapKey()`, which turns a physical key into a keypad index from 0x0 to 0xF, and set `keys[]`.
3. **Frame loop.** Sixty times a second, the loop runs `Step()` N times and then `TickTimers()` once.
4. **Machine.** `Step()` reads and writes the machine state, and its `DXYN` instruction XOR-draws sprites into `display[]` through `Draw()`. `Quirks` switches between version-specific behaviours.
5. **Output.** The loop turns `display[]` into ARGB pixels in a 64×32 streaming texture, which SDL scales up with nearest-neighbour filtering. While `soundTimer > 0`, square-wave samples are pushed to the audio stream.

### The frame loop

Each pass through the loop is exactly one 60 Hz frame:

```mermaid
flowchart TB
    Start(["Start"]) --> Poll["Poll SDL events<br/>update keys[]"]
    Poll --> Burst["Run Step() x N<br/>(default N = 11)"]
    Burst --> Tick["TickTimers()<br/>delay--, sound--, vblank = true"]
    Tick --> Sound{"soundTimer > 0?"}
    Sound -->|yes| Push["Top up audio queue<br/>to ~2 frames"]
    Sound -->|no| Clear["Clear audio queue"]
    Push --> Draw["display[] to texture<br/>RenderPresent"]
    Clear --> Draw
    Draw --> Wait["Sleep until nextFrame<br/>nextFrame += 1/60 s"]
    Wait --> Quit{"Quit or Esc?"}
    Quit -->|no| Poll
    Quit -->|yes| Done(["Clean up SDL"])
```

The design decisions behind the loop:

- **The CPU runs in bursts.** The original hardware ran roughly 500–1000 instructions per second, but games only see the result once per frame. Running N instructions and then drawing once gives the same result, at a fraction of the cost.
- **The timers tick once per frame, not per instruction.** A game that waits on the delay timer therefore runs at the same speed whatever N is. Only CPU-bound code speeds up.
- **The frame schedule is fixed.** The next deadline is `nextFrame += kFrameNs`, not "now + 16.7 ms", so small sleep errors don't add up over time. If the loop falls more than 5 frames behind, for example after pausing in the debugger, it resyncs instead of racing to catch up.

### One instruction

Every instruction is two bytes, stored big-endian. `Fetch()` reads them and moves `pc` forward **before** the instruction executes, so jumps and calls simply overwrite `pc`, and skips add 2.

```mermaid
sequenceDiagram
    autonumber
    participant L as Frame loop
    participant S as Step()
    participant F as Fetch()
    participant M as memory[]
    L->>S: Step()
    S->>F: Fetch()
    F->>M: read memory[pc], memory[pc+1]
    M-->>F: 0xD1 0x25
    F-->>S: op = 0xD125, pc += 2
    S->>S: decode: x=1, y=2, n=5
    S->>S: switch (op >> 12) selects case 0xD
    S->>M: Draw(V1, V2, 5) reads 5 sprite rows at I
```

In steps 4–6 the opcode is split into fields once: `x = (op & 0x0F00) >> 8`, `y = (op & 0x00F0) >> 4`, `n`, `nn` and `nnn`. The top hex digit then selects the instruction family in a `switch`. Every address computation is masked with `& 0xFFF`, so a buggy ROM can't read or write outside the 4 KB array.

### Waiting without blocking

Two instructions have to wait: `FX0A` waits for a key, and `DXYN` with display wait waits for the next frame. A loop inside `Step()` would freeze the program, because `keys[]` and the frame tick only update **between** frames. Instead, both instructions undo the `pc += 2` from `Fetch()` with `pc -= 2`, so the same instruction runs again on the next `Step()`. The wait is spread across frames while the window stays responsive.

`FX0A` waits for a key to be pressed **and released**, as the original did:

```mermaid
stateDiagram-v2
    [*] --> Scanning: FX0A runs, waitKey = -1
    Scanning --> Scanning: no key down (pc -= 2)
    Scanning --> Held: key k down, waitKey = k (pc -= 2)
    Held --> Held: k still down (pc -= 2)
    Held --> [*]: k released, VX = k, waitKey = -1
```

## Quirks

A **quirk** is an instruction that behaves differently on different CHIP-8 interpreters. The 1990 CHIP-48 rewrite, and SUPER-CHIP after it, changed several instructions, and later games came to depend on those changes. Each quirk is a `bool` in `Quirks`:

| Field | Controls | Original (default) | `modern` | `octo` |
|---|---|:---:|:---:|:---:|
| `vfReset` | 8XY1/2/3 also clear VF | on | off | off |
| `shiftVY` | 8XY6/E shift VY instead of VX | on | off | on |
| `memoryIncI` | FX55/65 advance I | on | off | on |
| `jumpVX` | BNNN becomes BXNN (uses VX) | off | on | off |
| `displayWait` | at most one sprite per frame | on | off | off |
| `clipping` | sprites clip at the edge instead of wrapping | on | on | off |

`Reset()` clears the machine with `memset`, so it saves and restores `quirks` around the `memset`. The settings survive a reset.

## Testing

[`roms/`](Chip8/Chip8/roms) holds the [Timendus CHIP-8 test suite](https://github.com/Timendus/chip8-test-suite). Run a test ROM and read the result on screen:

| ROM | Checks | Expected result |
|---|---|---|
| `1-chip8-logo.ch8` | the basics: jump, set, draw | the CHIP-8 logo |
| `2-ibm-logo.ch8` | the six instructions of the classic IBM demo | the IBM logo |
| `3-corax+.ch8` | every opcode | a check mark next to each one |
| `4-flags.ch8` | VF carry and borrow results | check marks |
| `5-quirks.ch8` | the six quirks (press **1** for CHIP-8) | check marks for the chosen platform |
| `6-keypad.ch8` | EX9E, EXA1, FX0A | pick a test with 1–3, then press keys and check what it reports |
| `7-beep.ch8` | sound timer | beeps while **C** (keypad B) is held |

![corax+ opcode test](docs/corax-test.png)

The quirks test passes for the CHIP-8 platform with the defaults, for SUPER-CHIP (modern) with `modern`, and for XO-CHIP with Octo-style settings.

## Project structure

```text
Chip8Emulator/
├── Chip8/
│   ├── Chip8.sln                 Visual Studio solution (x64 Debug/Release)
│   ├── vcpkg.json                dependency manifest: sdl3
│   ├── vcpkg-configuration.json  pins the vcpkg baseline (SDL 3.2.x)
│   └── Chip8/
│       ├── Chip8.h               the machine: state, Fetch/Step/Draw, font, quirks
│       ├── main.cpp              host: options, SDL window/input/audio, frame loop
│       ├── Chip8.vcxproj         C++20, static SDL3 via vcpkg
│       └── roms/
│           ├── 1-…8-*.ch8        Timendus test suite (GPL-3.0)
│           └── games/            CHIP-8 Archive games (CC0)
└── docs/                         screenshots for this README
```

<details>
<summary>Build details</summary>

- The project uses vcpkg **manifest mode** with the `x64-windows-static-md` triplet. SDL3 is linked statically, so `Chip8.exe` runs without any DLLs next to it.
- Static SDL3 needs a few Windows system libraries, which are listed in the project's linker settings: `winmm`, `setupapi`, `cfgmgr32`, `version` and `imm32`.
- To build from a Developer PowerShell:
  ```powershell
  msbuild Chip8\Chip8.sln /p:Configuration=Release /p:Platform=x64
  ```
  The program is written to `Chip8\x64\Release\Chip8.exe`.

</details>

## Limitations

- **CHIP-8 only.** SUPER-CHIP's 128×64 high-resolution mode and extra opcodes (`00FF`, `00FE`, scrolling) and XO-CHIP extensions are not implemented. They are reported as `Unknown opcode` in the console.
- **Visual Studio project only.** The code itself is portable C++20 and SDL3, but only an MSBuild project is provided.
- **The display is redrawn every frame**, whether or not it changed.

## License

The emulator source code is released under the [MIT License](LICENSE).

Bundled third-party files keep their own licenses:

- **Test ROMs** in `Chip8/Chip8/roms/` are from the [Timendus CHIP-8 test suite](https://github.com/Timendus/chip8-test-suite), GPL-3.0. See [`LICENSE-test-suite.txt`](Chip8/Chip8/roms/LICENSE-test-suite.txt).
- **Games** in `Chip8/Chip8/roms/games/` are from the [CHIP-8 Archive](https://github.com/JohnEarnest/chip8Archive), CC0 1.0.
- **SDL3** is downloaded and built by vcpkg at build time and is licensed under the zlib license.
