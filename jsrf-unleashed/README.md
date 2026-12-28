# The client, built into JSRF Unleashed

This folder is the source of the Archipelago client that the download on this repository's **Releases** page has built
into [JSRF Unleashed](https://github.com/JuMatt/JetSetRadioFuture-Unleashed): the client's code, the small hooks it
needs in JSRF Unleashed's own files, and the scripts to build it. There is no game code and no game data in it.

**Players don't need anything from here.** How to play is in the [main README](../README.md).

It is an alpha, tested on Windows only. It isn't part of JuMatt's JSRF Unleashed, so please report problems with it in
this repository, not upstream.

### Files it keeps

In JSRF Unleashed's data folder (beside **JSRF Unleashed.exe** for a portable install, otherwise
`%LOCALAPPDATA%\JSRF Unleashed`):
- `archipelago.txt`: the connection (`server=`, `slot=`, `password=` lines). The Connect window writes it. On platforms
  without that window, write it by hand.
- `tracker.txt`: the tracker window's place, size and buttons.
- `ap-cache\`: Archipelago's item-name lists, and one small progress file per seed and slot, so a restart doesn't
  announce or hand out items twice.

## Building

JSRF Unleashed is built from source as its
[README](https://github.com/JuMatt/JetSetRadioFuture-Unleashed#building-from-source)
describes, from your own `default.xbe`. This folder adds two steps: putting
the client in, and the Archipelago connection library,
[APCpp](https://github.com/N00byKing/APCpp).

1. **Get JSRF Unleashed 0.6.11**, the version these hooks were made for:

   ```sh
   git clone https://github.com/JuMatt/JetSetRadioFuture-Unleashed.git
   cd JetSetRadioFuture-Unleashed
   git checkout v0.6.11
   ```

   Then follow its building steps 1–3 to generate the game's code.
2. **Put the client in.** From this repository:

   ```sh
   sh jsrf-unleashed/apply.sh /path/to/JetSetRadioFuture-Unleashed
   ```

   This applies `hooks.patch` (small hooks in six of its files, and the
   credits in its NOTICE) and copies `port/rando/` in.
3. **Get APCpp at the tested commit and apply its patch.** The patch makes it
   a static library and adds what the client needs: the slot's unchecked
   locations, a call once the connection is complete, item flags and finders,
   and messages handed over rather than queued.

   ```sh
   git clone https://github.com/N00byKing/APCpp.git
   cd APCpp
   git checkout 3f2eb819877d7b2b3dbbf40e38181b191e098bd5
   git submodule update --init --recursive
   git apply /path/to/JetSetRadioFuture-Unleashed/port/rando/apcpp-fork.patch
   ```
4. **Configure with `-DJSRF_APCPP_DIR`.** Add it to JSRF Unleashed's `cmake`
   command, pointing at that APCpp checkout:

   ```sh
   cmake -S port -B build -DCMAKE_BUILD_TYPE=Release -DJSRF_APCPP_DIR=/path/to/APCpp
   ```

   Without it the engine builds without the Archipelago connection.
5. **Windows:** JSRF Unleashed's Windows build is cross-compiled on Linux.
   Follow the recipe at the top of its `launcher/windows/package.sh`, adding
   `-DJSRF_APCPP_DIR=...` and `-DJSRF_VERSION=0.6.11-ap5`.
   - IXWebSocket links `Crypt32` with a capital C. In llvm-mingw's
     `x86_64-w64-mingw32/lib`, add a link `libCrypt32.a -> libcrypt32.a`.
   - After `package.sh`, unpack its zip and run:

     ```sh
     sh port/rando/package_ap.sh <unpacked folder> <llvm-mingw dir> /path/to/APCpp build-win
     ```

     It adds the C++ runtime the engine now needs (`libc++.dll`,
     `libunwind.dll`) and the licences of APCpp and its libraries, and checks
     that every DLL is there.

### When the apworld changes

`port/rando/rando_tables.h` holds every location, item, flag and stage the
client uses, generated from `jsrf/data.py` and `jsrf/game.py`. After the
apworld's locations or items change:
1. Regenerate it, from an Archipelago source checkout with this repository's
   `jsrf` folder in its `worlds/`, using that checkout's Python:

   ```sh
   python jsrf-unleashed/gen_tables.py --archipelago /path/to/Archipelago jsrf-unleashed/port/rando/rando_tables.h
   ```
2. Build again from a clean JSRF Unleashed tree.

### What's in this folder

| File | What it does |
|---|---|
| `apply.sh` | puts the client into a JSRF Unleashed 0.6.11 tree |
| `hooks.patch` | the hooks in JSRF Unleashed's own files: `port/recomp_manual.c` (soul pickup, mission update, the green hint markers and pause-map dots, the soul's glow), `src/kernel/kernel_bridge.c` (file open, read, close), `src/nv2a_gl/nv2a_gl.c` (the Archipelago menu, F4, the notices), `src/input/xinput_device.c` (the controller state, for the traps), `src/kernel/kernel_memory.c` (memory the game frees becomes read-only instead of off-limits: the game reads a little past what it frees), `port/CMakeLists.txt`, and `NOTICE` |
| `gen_tables.py` | makes `rando_tables.h` from the apworld |
| `aplogo.py` | makes `rando_aplogo.h`, the Archipelago logo as a texture, from Archipelago's `data/icon.png` (needs Pillow, numpy and scipy) |
| `port/rando/rando.c`, `rando.h` | the engine side: the soul hook, the connection's life, the menu's requests |
| `port/rando/rando_ap.cpp` | the glue to APCpp: slot data, locations, items, messages, Death Link, hints and Hint Points, the souls' scout |
| `port/rando/rando_checks.c` | checks, items, holding, the crew, the soul counter, refills, traps set off, the save guard, progress put back |
| `port/rando/rando_traps.c` | what the trap items do: the cans, health, speed and controller changes (Auto Boost presses B for you) |
| `port/rando/rando_flow.c` | Corn's flow: the New Game skip, the locked-area bounce, the Tower question, the goal, the credits, Test Runs, Death Link, the guard against stages the disc doesn't have |
| `port/rando/rando_talk.c` | Corn's words and Garage, built at run time from your disc's files and served to the game's own reads (nothing on disk is changed); it serves `rando_soul.c`'s `Misc.dat` the same way |
| `port/rando/rando_soul.c` | the Graffiti Soul as the Archipelago logo and the logo on the Mystery Tape: your copy's `Misc.dat` with those two models changed and the logo's texture added |
| `port/rando/rando_aplogo.h` | the Archipelago logo as a 128 × 128 DXT3 texture (made by `aplogo.py`) |
| `port/rando/rando_font.c` | the notices' lettering, from your copy's `jetfont.dat` (`jsrf/jetfont.py` in C) |
| `port/rando/rando_win_ui.c` | the Connect window (Windows) |
| `port/rando/rando_track.c`, `rando_track.h` | the tracker's logic (the apworld's rules) and the snapshot the game thread hands to the window |
| `port/rando/rando_tracker_view.c`, `rando_tracker_view.h` | the tracker window's layout, as shapes and texts (no Windows code), the Hints page included |
| `port/rando/rando_tracker_win.c` | the tracker window (Windows): its own thread, drawn with GDI |
| `port/rando/rando_graffiti.c` | Custom Graffiti: reads the player's picture, writes the game's two formats (TGA and DXT3) and serves them to the game's own reads |
| `port/rando/rando_graffiti_view.c`, `rando_graffiti_view.h` | the Custom Graffiti window's layout (no Windows code) |
| `port/rando/rando_graffiti_win.c` | the Custom Graffiti window (Windows): the file picker, drag and drop |
| `port/rando/stb_image.h` | stb_image 2.34 by Sean Barrett (MIT or public domain), the picture reader |
| `port/rando/rando_mem.h` | safe reads of the game's memory |
| `port/rando/rando_tables.h` | generated from the apworld |
| `port/rando/apcpp-fork.patch` | the patch for APCpp |
| `port/rando/package_ap.sh` | adds the runtime DLLs and licences to a Windows package |

## Credits and licences

- The code in this folder is under this repository's MIT licence. It is built
  into **JSRF Unleashed** by JuMatt and its contributors (MIT; see its NOTICE
  for the parts under other licences).
- **[APCpp](https://github.com/N00byKing/APCpp)** by N00byKing (LGPL-2.1),
  with [IXWebSocket](https://github.com/machinezone/IXWebSocket) (BSD-3-Clause),
  [jsoncpp](https://github.com/open-source-parsers/jsoncpp) (MIT or public domain),
  [zlib](https://github.com/madler/zlib) (zlib licence) and
  [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache-2.0 or GPL-2.0-or-later).
- **The Archipelago logo** (`port/rando/rando_aplogo.h`, and the Graffiti Soul's model drawn after it), (c) 2022
  Krista Corkos and Christopher Wilson, [CC BY-NC 4.0](http://creativecommons.org/licenses/by-nc/4.0/).
