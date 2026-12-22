# Built-in client for JSRF Unleashed (alpha)

This folder puts the JSRF Archipelago client inside
[JSRF Unleashed](https://github.com/JuMatt/JetSetRadioFuture-Unleashed)
itself. You connect from the game's own **Archipelago** menu and play, with no
separate client running beside the game. It works with the same apworld and
the same seeds as the client in `jsrf/`, and does nearly everything that
client does (see [Not in it (yet)](#not-in-it-yet)). Its notices are drawn
into the game's own picture, so they also show in full screen.

It is an **alpha**, tested on **Windows** only. It isn't part of JuMatt's JSRF
Unleashed, so please report problems with it in this repository, not upstream.

Players don't need anything from this folder: the Windows download on this
repository's **Releases** page is a complete JSRF Unleashed with the client
inside. The folder holds its source: the client's code, the small hooks it
needs in JSRF Unleashed, and the scripts to build it. There is no game code
and no game data in it.

## What you need

- **Your own copy of the game**, as for JSRF Unleashed itself: the USA disc's
  files or a disc image of it.
- **Archipelago 0.6.8 or newer** with this repository's `jsrf.apworld`
  (v1.0a). The client's tables are made from that version of the apworld; a
  seed from a different version can send the wrong checks.
- **This JSRF Unleashed:** `JSRF-Unleashed-Archipelago-0.6.11-ap2-windows-x86_64.zip`
  from this repository's **Releases** page (Windows 10 or 11, 64-bit, OpenGL
  3.3). Unzip it anywhere and keep the `engine` folder beside
  **JSRF Unleashed.exe**. You can also build it yourself, as described under
  [Building](#building).

## Playing

1. **Make your YAML and generate** as for the external client (see the
   [setup guide](../jsrf/docs/setup_en.md)).
   - The archipelago.gg website can't generate JSRF seeds, because JSRF is a
     custom apworld. It can host one you generated yourself: upload the zip
     from Archipelago's `output` folder on its Host Game page.
2. **Run JSRF Unleashed.exe.** It isn't signed, so the first time Windows
   may say it protected your PC: click **More info**, then **Run anyway**. The
   first time, it also asks where to keep its settings (in its own folder, or
   `%LOCALAPPDATA%\JSRF Unleashed`), then where your game is: the folder with
   `default.xbe` in it, or the folder with your disc image (`.iso`), which it
   offers to unpack once. Play in a window for the next step: the menu bar is
   hidden in full screen (F11 switches). Until it has been connected once, a
   notice points you to the menu.
3. **Archipelago › Connect…** opens a small window. Enter:
   - **Server**, for example `archipelago.gg:12345` or `localhost:38281`;
   - **Slot name**, the `name` from your YAML;
   - **Password**, if the room has one.

   They are saved in `archipelago.txt` in JSRF Unleashed's data folder: beside
   `JSRF Unleashed.exe` for a portable install, otherwise
   `%LOCALAPPDATA%\JSRF Unleashed`. Next time it connects by itself.
4. **Start a New Game in an empty save slot.** Corn explains the rules and
   names your starting area, then sends you to the free-skate Garage.

If the seed was made with a different release of the apworld, a notice
says so: some checks may not match.

Don't run the external JSRF Client at the same time. To play two slots on one computer, give each its own copy of
the JSRF Unleashed folder: two engines in one folder share `archipelago.txt`
and `last-run.log`. Saves live in the game folder (`UDATA`), shared by every
install, so keep one save slot per seed.

### What happens in the game

Everything on the [game page](<../jsrf/docs/en_Jet Set Radio Future.md>):
- **Checks:**
  - Graffiti Souls, Street Challenge souls included;
  - tag spots (option);
  - Mystery Tapes;
  - rival battles;
  - Jet ranks;
  - character unlocks.

  A check found in an area you haven't unlocked is held until the Unlock
  arrives.
- **Items:**
  - **Area Unlocks.** Skate into a locked area and Corn tells you so and sends
    you back to the Garage.
  - **Gouji's Tower Unlock.**
  - **Graffiti Souls**, which the soul counter follows.
  - **Characters and gangs**, which join your crew.
  - **Mystery Tapes**, which open an area's Street Challenges.
  - **Spray Can Refill and Health Refill.**
- **Corn in the free-skate Garage** tells you what the goal still needs. With
  the Gouji goal, once everything is in, he asks whether you want to go to
  Gouji's Tower.
- **Roboy's Test Runs:** the story chapter is set so that Roboy offers an
  area's Test Runs once all of its souls are yours. After a Test Run you are
  brought back to the free-skate Garage.
- **Death Link** (when the slot has it on):
  - Going down sends a death, and so does losing a rival battle or retrying
    one.
  - A death from someone else knocks you out once you are skating in an area.
- **Saves are tied to their seed.** A save from another seed, or with
  progress the seed hasn't seen, sends nothing. **Archipelago › Use This
  Save** ties it anyway (the external client's `/usesave`). After a game over,
  when you continue from an older save, everything you had done since is put
  back.
- **Goal:** beating Gouji, or reaching the Jet ranks your YAML asks for, is
  sent to the server.

### Notices

Up to three lines at once in the bottom-left corner, in the game's own
lettering (read from your copy's `Media\Font\jetfont.dat`):

| Notice | When |
|---|---|
| You found your own **Graffiti Soul** | you found an item of yours |
| Alice found your **Mystery Tape** | another player found it |
| You start with **Dogenzaka Hill Unlock** | your starting items |
| Received **Spray Can Refill** | the server gave it (`/send`, `!getitem`) |
| You sent **Power Star** to Bob | your check held someone else's item |

Item names have the Archipelago Text Client's colours:
- **progression:** plum;
- **useful:** slate blue;
- **filler:** cyan;
- **trap:** salmon.

When many come at once, a few are shown and the rest are counted ("And 5 more
items sent to other players").

### Tracker

**Archipelago › Tracker…** or **F4** (F4 again closes it; Alt+F4 still quits)
opens a window beside the game. It stays open and updates by itself while you
play.
- **Top:** the goal's progress (Tower Unlock, Graffiti Souls, tag spots,
  Street Challenges, or Jet ranks), green once met.
- **Left:** every area, with how many checks you can get now and how many are
  left. It also says whether an area is locked, has no way in yet, or (with
  Mystery Tape items) has its tape.
- **Right:** the selected area's checks by kind, with the soul number (as the
  wiki counts them) for Graffiti Souls and Street Challenges:
  - **green:** your items let you get it now;
  - **red:** not yet, with the reason: an Unlock, a way in, or a Mystery Tape;
  - **amber:** found in the game, waiting for its area's Unlock;
  - **grey:** done.
- **Buttons:** **All** or **Can get now**, **Hide done**, and **Always on
  top**, which keeps it over the game, also in full screen. The mouse wheel
  scrolls either side.

"Can get now" follows the apworld's own rules: the area's Unlock and a way in
from the Garage, the extra areas some spots need, the Mystery Tape for Street
Challenges, and Roboy's Test Runs for Jet ranks and the Test Run characters.

### Not in it (yet)

- **Hints, chat and `!` commands:** run the Archipelago Text Client beside the
  game, connected to the same slot.
- **The external client's `/unlocks` and `/tapes` lists.** The tracker shows
  which areas are open and which tapes you have.
- **The pause screen's soul total** counts the souls you picked up as well as
  your Graffiti Soul items, so it can be higher than the items you have.
- **Other platforms.** Only the Windows build has been played. The Connect
  window is Windows only; elsewhere, write `archipelago.txt` by hand:

  ```
  server=archipelago.gg:12345
  slot=YourName
  password=
  ```

### Files it keeps

In the data folder:
- `archipelago.txt`: the connection;
- `tracker.txt`: the tracker window's place, size and buttons;
- `ap-cache\`: Archipelago's item-name lists, and one small progress file per
  seed and slot, so a restart doesn't announce or hand out items twice.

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

   This applies `hooks.patch` (small hooks in four of its files, and the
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
   `-DJSRF_APCPP_DIR=...` and `-DJSRF_VERSION=0.6.11-ap2`.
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
| `hooks.patch` | the hooks in JSRF Unleashed's own files: `port/recomp_manual.c` (soul pickup, mission update), `src/kernel/kernel_bridge.c` (file open, read, close), `src/nv2a_gl/nv2a_gl.c` (the Archipelago menu, F4, the notices), `port/CMakeLists.txt`, and `NOTICE` |
| `gen_tables.py` | makes `rando_tables.h` from the apworld |
| `port/rando/rando.c`, `rando.h` | the engine side: the soul hook, the connection's life, the menu's requests |
| `port/rando/rando_ap.cpp` | the glue to APCpp: slot data, locations, items, messages, Death Link |
| `port/rando/rando_checks.c` | checks, items, holding, the crew, the soul counter, refills, the save guard, progress put back |
| `port/rando/rando_flow.c` | Corn's flow: the New Game skip, the locked-area bounce, the Tower question, the goal, Test Runs, Death Link |
| `port/rando/rando_talk.c` | Corn's words and Garage, built at run time from your disc's files and served to the game's own reads (nothing on disk is changed) |
| `port/rando/rando_font.c` | the notices' lettering, from your copy's `jetfont.dat` (`jsrf/jetfont.py` in C) |
| `port/rando/rando_win_ui.c` | the Connect window (Windows) |
| `port/rando/rando_track.c`, `rando_track.h` | the tracker's logic (the apworld's rules) and the snapshot the game thread hands to the window |
| `port/rando/rando_tracker_view.c`, `rando_tracker_view.h` | the tracker window's layout, as shapes and texts (no Windows code) |
| `port/rando/rando_tracker_win.c` | the tracker window (Windows): its own thread, drawn with GDI |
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
