# XMOW-nx — X-Men Origins: Wolverine for Nintendo Switch

Unofficial homebrew port of **X-Men Origins: Wolverine – Uncaged Edition** for Nintendo Switch, made from the Xbox 360
edition. ReXGlue recompiles the game's PowerPC code to ARM64. The app layer comes from
[gears2-nx](https://github.com/VasilkovND/gears2-nx): it processes the Xenos graphics commands and draws with Deko3D using
the game's own translated shaders.

> [!NOTE]
> **Version 1.1 (build 1.1.0): ready NRO + new Windows installer.** No building and no Python needed. The installer builds
> the game files and the shaders from your own disc. See [Install](#install) and [Reporting bugs](#reporting-bugs). From now
> on, updates are mainly fixes for bugs that turn up, or a new build if a big performance gain appears.
>
> **Updated 22 Dec 2026:** new play profile (PGO), lab fog fixed, 229 more shader variants in the installer, and the CPU/GPU
> boosts react to processor load instead of fps. The Chinese download no longer includes the NRO: copy `chinese.dat` next to
> `XMOW.nro` and pick CHINESE in SETTINGS. Nothing else changed: if you have 1.0, just replace `XMOW.nro` and `xmow.toml`.

[Install](#install) · [Reporting bugs](#reporting-bugs) · [Current status](docs/estado.md) · [How to build](docs/build.md) · [Screenshots](#screenshots-on-the-switch) · [References](docs/referencias.md) · [Legal notice](#legal-notice)

## Credits and references

**How I work:** honestly, I'm more of a Dr. Frankenstein. I take techniques and pieces from many ports, fit them together, and create whatever is still missing for each game to run. The biggest gains come from people who build things from scratch: **ChanseyIsTheBest** (the renut_nx base behind almost all the new 360 ports) and **StevensND** (NFSMW-NX, LM-NX, Gears-NX, and years of Switch mods and 60 fps patches). Without them, almost nothing here would run as well as it does, or get here so fast. Thank you! This port started from VasilkovND's gears2-nx, with pieces from singularity-nx, masseffect-nx and LoS1-nx.

### Original game

- **X-Men Origins: Wolverine** was developed by **Raven Software** and published by **Activision** (2009). The *Uncaged
  Edition* is the Xbox 360 and PlayStation 3 version. It runs on **Unreal Engine 3** from **Epic Games**.
- **Wolverine** and the **X-Men** are **Marvel** characters.

The game, characters, art, music, voices and design belong to these companies and the teams who made them. If you like this
port, please support the official versions.

### Port and tools

- **VasilkovND** for gears2-nx, the base of this port: app layer, Deko3D renderer on the NX SDK, SDK patches, shader
  pipeline and codegen passes. [gears2-nx](https://github.com/VasilkovND/gears2-nx)
- **Santiago Quiroz Upegui and contributors** for the Gears of War 2 PC port, the source of the trap, memory barrier and
  *spin hint* passes, and **OverkillLabs3** for gears-judgement-recomp.
  [gears-of-war-2-pc-port](https://github.com/santiquiroz/gears-of-war-2-pc-port) · [gears-judgement-recomp](https://github.com/OverkillLabs3/gears-judgement-recomp)
- **Tom Clay, the Xenia contributors and nx-mod** for the recompiler, runtime and Switch support.
  [ReXGlue](https://github.com/rexglue/rexglue-sdk) · [ReXGlue SDK NX](https://github.com/nx-mod/rexglue-sdk-nx)
- **panalexeu** for singularity-nx: the patch that turns off *predicated tiling* in the game itself and 7 SDK patches.
  [singularity-nx](https://github.com/panalexeu/singularity-nx)
- **nebadasSwifty** for masseffect-nx, the base of the codegen gap search. [masseffect-nx](https://github.com/nebadasSwifty/masseffect-nx)
- **FurryLilManChild** and contributors for LoS1-nx, the source of the XDVDFS extractor. [LoS1-nx](https://github.com/FurryLilManChild/LoS1-nx)
- **hedge-dev**, **devkitPro**, **SwitchWakerHD** and **Khronos** for the tools used in shader translation.
  [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) · [uam](https://github.com/devkitPro/uam) · [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross)

See where each part came from, and what is this port's own work, in [References](docs/referencias.md) (in Portuguese).

## Videos on a physical Switch (0.1.34s)

- [Gameplay 1](docs/videos/xmow-gameplay-1.mp4)
- [Gameplay 2](docs/videos/xmow-gameplay-2.mp4)

## Install

From the [v1.1 release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1), download `XMOW-nx-v1.1.zip` (NRO,
`xmow.toml` and readme) and the installer `XMOW-nx-installer-v1.1.zip` (new installer, not the same as 0.1.34s). The game is
not included.

1. Extract the installer and run `xmow_setup.exe` (Windows). Give it your own Xbox 360 `.iso` (**Uncaged Edition**, no title
   update) or the extracted disc folder, and an output folder. It extracts the game to `switch\XMOW\game_root` and builds the
   shader files from your disc, checking each one. It takes 30 to 45 minutes and needs about 10 GB free on the PC. Nothing is
   uploaded.
2. Copy the `switch` folder from `XMOW-nx-v1.1.zip` and the `switch` folder the installer made to the root of the SD card.
   Both go to `/switch/XMOW/`.
3. Open it through an NSP forwarder (or the Homebrew Menu in application mode): the port needs the full application memory.

**Coming from 0.1.34s or the 0.1.35 boost build:** the game files and shaders are the same; just replace `XMOW.nro` and
`xmow.toml`.

**Updating from v1.0:** replace `XMOW.nro` and `xmow.toml` (the new `xmow.toml` has the new defaults; to keep yours, replace
only `XMOW.nro`).

**Simplified Chinese (简体中文):** extra download `XMOW-nx-v1.1-chinese.zip` in the same release (3DM translation; steps in its
LEIA-ME).

The game follows the console language, as on the Xbox 360 (the disc has English, French, Spanish and Italian; anything else
plays in English). SETTINGS > LANGUAGE picks another one after restarting the game.

### ⚡ Want more performance? Use the auto boost

Press `+` or `−` to open the port menu. The boosts only turn on when the game is heavy, then turn off by themselves.

| Option | Default | Up to |
| --- | --- | --- |
| CPU BOOST | 1428 MHz | 1785 MHz |
| GPU BOOST | OFF | 768 MHz |

Higher values use more battery and make the console warmer.

### New in 1.1 (build 1.1.0)

- **Lab fog fixed:** black boxes that could appear on screen came from the fog being drawn with two different sizes. The fog
  itself stays as it was.
- **New play profile (PGO):** from six longer play sessions.
- **229 more shader variants in the installer.**
- **RUMBLE is a single row:** OFF or 25-100 % (default 25 %). The CONTROLS tab is gone.
- **CPU BOOST and GPU BOOST follow each processor's load, not the fps.** CPU BOOST goes up to 1428 MHz by default. GPU BOOST is
  OFF by default.
- **VIEW DISTANCE defaults to 100 %:** below that, distant parts of some lab scenes disappeared.
- **Internal resolution fixed at 960x540 by default,** handheld and docked. AUTO (handheld) stays in the menu.

### New in 1.0 (build 0.1.39)

- **Faster CPU code:** better recompiler settings and a build optimized with a real play profile (PGO + LTO). In the tests
  (same scene, same settings): average fps 28.9 -> 29.8; worst 1 % of frames 18.5 -> about 21 fps; frames over 40 ms
  7.9 % -> 1.5 %. The CPU boost was almost never needed.
- **New menu:** `+` or `−` opens the menu on SETTINGS; `L` / `R` switch tabs (SETTINGS, ACHIEVEMENTS, CONTROLS, GRAPHICS,
  FRAME PACING, GPU AND CACHE, DEKO RENDERING, AUDIO, PORT FIXES, LOGS AND DIAGNOSTICS); `+` closes and saves automatically.
  Rows marked `*` apply after a restart. The old `L + R + →` / `L + R + ←` shortcuts are gone.
- **SETTINGS** holds what most players need: language, frame rate cap (30, or 60 EXPERIMENTAL), resolutions (handheld and
  docked, internal and output, dynamic resolution), rumble, Xbox button layout, mute, upscaler, sharpness, shadows, detail,
  view distance, lighting, fog, FPS counter, the boosts and RESTORE DEFAULTS (goes back to this release's settings; press A
  twice).
- **CPU BOOST and GPU BOOST are part of the build** (they were a separate download), in SETTINGS: when a processor reaches its
  limit, its clock goes up to the ceiling you picked and comes back down afterwards.

> **Overclock notice:** with CPU BOOST / GPU BOOST on, the port raises the CPU and GPU clocks while that processor is at its
> limit and gives them back afterwards and when the game closes. All ceilings are within the console's own clock tables.
> Higher clocks mean more heat and battery use. Use at your own risk: the author is not responsible for any damage. Turn both
> off in SETTINGS if you prefer stock clocks.

**Shaders:** the installer builds the library of 16,457 shaders and the precompiled cache from your disc, so almost everything
is ready. A few shaders are still compiled on the console the first time an area shows them; they are saved to the SD card
(`/switch/XMOW/cache`), so a short stutter on a first visit is gone on later ones. While it compiles,
`NEW SHADERS: COMPILING n - PRESS START TO WAIT` shows in the top left corner: press START to pause until it finishes, if it
bothers you. SETTINGS > SHADER COMPILE NOTICE turns the notice off.

**Known issues:** in the lab tanks, sometimes the glass glows white instead of clear (restarting the game fixes it); in the
boat section, some bullet tracers fade out close to the gun.

## Reporting bugs

Bugs can show up. If you find one, open an [issue](https://github.com/ramonDias07/XMOW-nx/issues/new/choose) with the
following, which is what we need to fix it:

1. Note what happened, where (level / area), what you did right before, and whether it happens again.
2. Turn the log on: menu (`+` or `−`) > **LOGS AND DIAGNOSTICS** tab > **PLAY MODE: NO**, **LOG LEVEL: INFO**. Close with `+`.
3. Restart the game and repeat the problem. A picture or video helps (`L3 + R3` captures the screen).
4. Attach a `.zip` with the whole `/switch/XMOW/logs/` folder (including `logs/rex`), your `/switch/XMOW/xmow.toml`, the files
   from the time of the problem in `/atmosphere/crash_reports/`, `/atmosphere/fatal_reports/` and
   `/atmosphere/erpt_reports/`, the picture/video, and say whether you were in handheld or docked and which clock profile you
   used.
5. Afterwards, go back to **PLAY MODE: YES** and **LOG LEVEL: OFF**.

## Status

Current version: **1.1** (build 1.1.0) ([release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1), tested on a
physical Switch). Changes since 0.1.16 are in [release-v0.1.34f.md](docs/release-v0.1.34f.md); after that, in the notes of the
[v0.1.34s](https://github.com/ramonDias07/XMOW-nx/releases/tag/v0.1.34s),
[v1.0](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.0) and
[v1.1](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1) releases. The 4 Dec update of 1.0 only added
`achievements/names.toml` (in `/switch/XMOW/xmow/achievements/`).

| Area | Status |
| --- | --- |
| Physical Switch | The first level is playable from start to finish, with HUD, cutscenes, audio and menus. |
| Performance | Handheld with 3D at 960x540: 29.8 fps average in the tests (cap of 30), slow frames are rare; built-in CPU/GPU boost. |
| Docked | Its own automatic profile: internal resolution 1280x720, output 1920x1080 (2560x1440 experimental), upscaler OFF/LINEAR/CAS/FSR1. |
| Language | Follows the console (English, French, Spanish or Italian); SETTINGS > LANGUAGE picks another one. |

## Building from source (optional)

- Your own `.iso` dump of the Xbox 360 disc **X-Men Origins: Wolverine – Uncaged Edition (USA, Europe)**, no title update. The
  input file is `default.xex` with SHA-256 `2f987f7ba3415bf9d1bc63bac3e671fd534eb33bb53878e816500c01bcd15378` (Title ID
  `41560816`).
- A Nintendo Switch with access to the Homebrew Menu in application mode (or an NSP forwarder) and an SD card with room for
  the extracted disc (about 6.9 GB) and the shaders (about 650 MB).
- Windows with Python, CMake, Ninja, LLVM-MinGW, DXC, devkitPro and the host `rexglue`, as explained in the
  [build guide](docs/build.md) (in Portuguese).

The extractor copies the disc to `assets/game_root`. The recompilation and the shaders are generated locally from your dump.
The output goes to `out/sd/switch/XMOW/`, with the extracted disc in `game_root/` inside it.

## What's in the code

| Folder | Contents |
| --- | --- |
| `app/` | App layer (from gears2-nx, adapted to Wolverine), Switch CMake, `xmow.toml` settings and the codegen manifest with the game's extra functions. |
| `patches/` | Changes to the ReXGlue SDK NX (gears2-nx layer and XMOW changes), applied over a fixed commit. |
| `tools/` | SDK setup, disc extraction, codegen and passes over the generated code, shader pipeline and build. |
| `docs/` | Build guide, test status and history, references. |

## On the Switch

| Command | What it does |
| --- | --- |
| `+` or `−` | Port menu (opens on SETTINGS; `L` / `R` switch tabs; `+` closes and saves). |
| `L3 + R3` | Screenshot. |
| `START` | With the shader notice on screen, pauses until the compilation finishes. |

The port writes logs to `/switch/XMOW/logs/`. Shaders missing from the library go to `shaders_dump/`.

## Screenshots on the Switch

Captured on a physical Switch, on a recent build: the cutscenes already show with a correct picture. The gameplay status is in
[Current status](docs/estado.md) (in Portuguese).

![Opening cutscene with the game's title](docs/screenshots/cutscene.jpg)

## Contributing

Console tests, suggestions and pull requests are welcome. If you test it, tell us the build, the scene and what shows on
screen, and attach `logs/` and, if you have one, an `L3 + R3` capture. To propose a rendering fix, describe the affected draw or
pass and, if possible, compare before and after captures of the same scene.
[Issues](https://github.com/ramonDias07/XMOW-nx/issues) · [Contributors](CONTRIBUTORS.md)

If you find the project useful, leave a star on GitHub to follow the repository.

## Support

If you enjoy my work and want to support me:

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/houndbrramon)

## Legal notice

This is an unofficial, non-commercial fan project. It is **not affiliated with, sponsored or endorsed by** Activision, Raven
Software, Marvel, Disney, Epic Games, Microsoft or Nintendo.

- *X-Men*, *Wolverine* and related characters are trademarks and protected works of Marvel. The game is © Activision.
  *Unreal Engine* is a trademark of Epic Games.
- *Xbox 360* is a trademark of Microsoft Corporation and *Nintendo Switch* is a trademark of Nintendo. The names appear here
  only to indicate compatibility.
- This project **does not distribute** the game, its data files, audio, video, textures, shaders or keys. The installer builds
  the game files and shaders from a legally acquired original disc and a dump you made yourself. Do not ask for or share ISOs
  or game files.
- Rights holders with a concern can open an [issue](https://github.com/ramonDias07/XMOW-nx/issues), and the material will be
  reviewed or removed promptly.

## Licenses

This port's code is under GPL-3.0, the same as gears2-nx. Third-party components keep their licenses in
[`licenses/`](licenses/) and in their own trees. GPL-3.0 applies only to the code in this repository and does not cover the
original game or data extracted from it. The dump, game files, derived shaders and caches, and saves stay on the PC and SD
card of whoever installs it. The installer (`tools/installer/`) is also GPL-3.0, and the licenses of the tools bundled in it
are in the package itself.
