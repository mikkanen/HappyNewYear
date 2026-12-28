# Happy New Year 2027 – Audio-Reactive Fireworks Visualizer

A real-time, audio-reactive New Year's fireworks and Northern Lights visualizer built with **C++23** and **SFML**. The application captures system audio directly from the operating system, performs real-time 3-band FFT spectral analysis, and launches fireworks (Chrysanthemum, Willow, and Ring bursts) in sync with the music beneath shimmering aurora borealis, twinkling stars, and a winter cabin scene.

When the music stops, the sky settles down and a golden glowing **"Happy New Year 2027!"** greeting fades in gently across the night sky.

Tested across **Linux (Fedora 45)**, **macOS**, and **Windows 11**.

![Happy New Year 2027 – Greeting](assets/screenshot1.png)

![Happy New Year 2027 – Fireworks](assets/screenshot2.png)


> **Watch the 60 FPS Demo Videos:**
> * [Happy New Year 2027 – ABBA - Happy New Year](https://www.youtube.com/watch?v=VZAJvbBjd8M)
> * [Happy New Year 2027 – U2 - 'New Year's Day'](https://www.youtube.com/watch?v=n7OlKe4WfYM)

---

## Features

* **Beat-Synced Fireworks Physics:** Bass transients launch rockets into the sky; midrange controls burst size and color palettes; treble adds glittering *crackling* spark tails.
* **Three Burst Types:** Chrysanthemum, Willow (slow-falling golden trails), and symmetrical Ring bursts rendered with additive blending (`sf::BlendAdd`).
* **Winter Night Atmosphere:** Music-reactive aurora borealis oscilloscope, twinkling frost-night stars, snow-covered trees, a cozy cabin with drifting chimney smoke, and dynamic snow reflections.
* **Automatic New Year Greeting:** Detects when a song ends (after 2 seconds of silence) and softly fades in a golden glowing *"Happy New Year 2027!"* message.
* **Native Cross-Platform Audio Capture:**
  * **Linux:** PulseAudio / PipeWire (`libpulse-simple`)
  * **macOS:** CoreAudio (`AudioToolbox` / `CoreAudio`)
  * **Windows 11:** WASAPI Loopback (`ole32` / `avrt`)

---

## Controls

| Key | Action |
|---|---|
| **Space** | Launch a large manual firework burst |
| **F11** | Toggle fullscreen / windowed mode |
| **F12** | Save a PNG screenshot to the project directory |
| **Esc** / **Q** | Exit the application |

---

## Requirements

* A **C++23**-compliant compiler (GCC 13+, Clang 16+ / AppleClang, or MSVC / Visual Studio 2022–2026)
* **CMake** 3.20 or newer
* **SFML 2.6.x** (`sfml-graphics`, `sfml-window`, `sfml-system`, plus `sfml-main` on Windows)

---

## Building and Running

### 1. Linux (Fedora)

Install the required development packages and build:

```bash
sudo dnf install -y SFML-devel pulseaudio-libs-devel cmake gcc-c++

git clone [https://github.com/mikkanen/HappyNewYear.git](https://github.com/mikkanen/HappyNewYear.git)
cd HappyNewYear

cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/HappyNewYear
```

### 2. macOS

Install CMake, SFML 2, and BlackHole via Homebrew:

```bash
brew install cmake sfml@2 blackhole-2ch

git clone [https://github.com/mikkanen/HappyNewYear.git](https://github.com/mikkanen/HappyNewYear.git)
cd HappyNewYear

cmake -B build -DCMAKE_PREFIX_PATH="$(brew --prefix sfml@2)" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/HappyNewYear
```

Audio Routing on macOS (BlackHole 2ch)
1.  Open Audio MIDI Setup and create a Multi-Output Device combining your speakers/headphones and BlackHole 2ch (enable Drift Correction for BlackHole 2ch, 48,000 Hz).

2.  In System Settings → Sound, set Output to Multi-Output Device and Input to BlackHole 2ch.

3.  Grant microphone/audio input permission to your terminal when prompted.


### 3. Windows 11

Visual Studio 2022 / 2026 + SFML 2.6.2 (MSVC)
1.  Download SFML 2.6.2 (Visual C++ 64-bit) from sfml-dev.org and extract it (e.g., to C:\SFML-2.6.2).

2.  Configure and build in PowerShell:

```PowerShell

git clone [https://github.com/mikkanen/HappyNewYear.git](https://github.com/mikkanen/HappyNewYear.git)
cd HappyNewYear

cmake -B build -DSFML_DIR="C:/SFML-2.6.2/lib/cmake/SFML"
cmake --build build --config Release -j

```

1.  Copy the .dll files from C:\SFML-2.6.2\bin\ into build\Release\ and run:

```PowerShell
.\build\Release\HappyNewYear.exe

```

### License
This project is licensed under the MIT License – see the LICENSE file for details.

Copyright (c) 2026 Markku Mikkanen
