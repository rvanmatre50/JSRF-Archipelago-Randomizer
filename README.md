# Jet Set Radio Future for Archipelago

An [Archipelago](https://archipelago.gg) randomizer for Jet Set Radio Future, played on
[JSRF Unleashed](https://github.com/JuMatt/JetSetRadioFuture-Unleashed) with the Archipelago client built into the game:
connect from the game's own menu and play, with nothing running beside it.

**Current release:** v1.10a: the apworld v1.10a with JSRF Unleashed 0.6.11-ap5 (hints in the tracker, Hint Points,
and Graffiti Souls and Mystery Tapes that look like Archipelago items). Windows only.

## What it does

You skate the city as it is after the story, with the Garage as your hub. Every area stays locked until its Unlock item
arrives, and what you find in the city is sent out to the multiworld.

**Checks**

| Check | How many |
| --- | --- |
| Graffiti Souls lying in the levels | 40 |
| Graffiti Souls from Street Challenges | 65 |
| Mystery Tapes | 13 |
| Rival gang battles (Doom Riders, Love Shockers, Immortals) | 3 |
| Recruited characters (Rhyth, Boogie, Cube, Jazz, Soda) | 5, or 17 with the Test Run characters |
| Jet ranks on Roboy's Test Runs | 39 |
| Graffiti tag spots (on by default) | 573 |

**Items:**
- an Unlock item for each area;
- every character;
- Mystery Tape items (an area's Street Challenges open with its tape);
- Graffiti Soul items;
- Gouji's Tower Unlock;
- Spray Can and Health refills as filler, and Hint Points (see Hints below);
- traps, if you turn them on (see below).

**Goals:** defeat Gouji in Gouji's Tower, or earn a set number of Jet ranks on Roboy's Test Runs.

**Death Link** (optional):
- Going down sends a death to everyone with Death Link, and so does losing or retrying a rival gang battle.
- A death from someone else knocks you out once you're skating in an area.
- After a game over, everything you had done since your last save is put back.

**Traps** (optional, off by default) take the place of some refills:

| Trap | What it does |
| --- | --- |
| Spray Can Spill | you drop half of your spray cans |
| Death's Door | your health goes down to 1 |
| Auto Boost | you boost off whether you like it or not, burning 10 spray cans (all of them if you have fewer) |
| Leaky Cans | for 20 seconds, spray cans you pick up don't count |
| Backwards Day | for 15 seconds, left and right are swapped |
| Butterfingers | for 15 seconds, jump and spray swap buttons |
| Speed Limit | for 15 seconds, your top speed is capped and boosting is off |

- **How many:** **Traps By** picks Percent of Filler (**Trap Percent**, 0–100) or Set Number (**Trap Count**, 0–500).
- **Which:** **Trap Mix** is Equal (an even split) or Random Weights (a random weight per trap for each seed, no trap
  more than a third of the traps, the mix in the spoiler log). With 7 or more traps, every trap shows up at least once.
- **In the game:** a trap waits until you have been skating in an area for a moment, then they go off one at a time.
  The timers only run while you skate in an area. No trap can cause a game over or a Death Link, and none goes off twice,
  even after a restart.

## What you need

- **Windows 10 or 11, 64-bit,** with graphics drivers for OpenGL 3.3.
- **Your own copy of Jet Set Radio Future (USA):** the game's files, or a disc image of it. Nothing from the game is in
  this repository or its downloads.
- **The download:** `JSRF-Unleashed-Archipelago-0.6.11-ap5-windows-x86_64.zip` from this repository's **Releases**
  page. It is a complete JSRF Unleashed with the client inside, so you don't install JSRF Unleashed first.
- **To make your options file and generate:** [Archipelago](https://github.com/ArchipelagoMW/Archipelago/releases/latest)
  0.6.8 or newer with `jsrf.apworld` (also on the **Releases** page).

## Getting started

1. **Add the world to Archipelago.** Put `jsrf.apworld` in the `custom_worlds` folder of your Archipelago install, or
   use **Install APWorld** in the Archipelago Launcher.
2. **Make your options file.** Use the Launcher's **Options Creator** for Jet Set Radio Future.
   [`Jet Set Radio Future.yaml`](<Jet Set Radio Future.yaml>) is the same file with every option at its default.
3. **Generate and host** as usual.
   - The archipelago.gg website can't generate JSRF seeds, because JSRF is a custom world.
   - It can host one you generated yourself: upload the zip from Archipelago's `output` folder on its **Host Game**
     page.
4. **Unzip the download** anywhere and run **JSRF Unleashed.exe**.
   - The first time, Windows may say it protected your PC (the program isn't signed): click **More info**, then
     **Run anyway**.
   - It then asks where to keep its settings, and where your game is: the folder with `default.xbe` in it, or the
     folder with your disc image (`.iso`), which it offers to unpack once.
5. **Connect.** In the game's window (the menu bar is hidden in full screen; F11 switches), open
   **Archipelago › Connect…** and enter:
   - the server, for example `archipelago.gg:12345`;
   - your slot name, the `name` from your options file;
   - the room's password, if it has one.

   It remembers them and connects by itself next time.
6. **Start a New Game in an empty save slot.** Corn explains the rules and names your starting area, then sends you to
   the free-skate Garage.

## Playing

- **Locked areas:** skate into an area you don't have yet, and Corn stops you and sends you back to the Garage. A check
  you find in an area that isn't unlocked yet is held until its Unlock arrives.
- **Corn in the Garage** tells you what your goal still needs. With the Gouji goal, once everything is in, he asks
  whether you want to go to Gouji's Tower.
- **Roboy's Test Runs** open for an area once all of its Graffiti Souls are yours. After a Test Run you are brought back
  to the free-skate Garage.
- **Saves are tied to their seed.** Keep one save slot per seed. A save from another seed sends nothing.
  **Archipelago › Use This Save** ties the loaded save to your seed anyway.
- **To play two slots on one computer,** give each its own copy of the folder.

### Notices

Up to three lines at once in the bottom-left corner, in the game's own lettering:

| Notice | When |
| --- | --- |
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

### Archipelago items in the game

- **Graffiti Souls** lying in the levels are drawn as the Archipelago logo: six balls in a ring, as see-through as the
  game's soul and spinning the way it does. Once you're connected, a soul's glow shows what it holds:
  - **plum:** a progression item;
  - **blue:** a useful one;
  - **white:** anything else (traps aren't given away), or once it has been found.
- **Mystery Tapes** carry the Archipelago logo in place of their red question mark.
- Both come from the game's own `Media\Misc\Misc.dat`, changed as the game reads it at start-up. Your game files stay
  as they are; the game's cache copy of that file is padded with zeros to the new size.

### Tracker

**Archipelago › Tracker…** or **F4** opens a window beside the game that shows what you can get now. F4 again closes
it.
- **Top:** your goal's progress.
- **Left:** every area, with how many checks you can get now and how many are left.
- **Right:** the selected area's checks, with soul numbers as the wiki counts them:
  - **green:** your items let you get it now;
  - **red:** not yet, with the reason;
  - **amber:** found in the game, waiting for its area's Unlock;
  - **grey:** done.

**Always on top** keeps it over the game, also in full screen. It updates by itself and remembers its place. While
the game is paused or loading it says **Waiting for the game** and keeps showing what it last had.

### Hints

The tracker's **Hints** entry, at the top of its left list, shows your hint points and what a hint costs. Its page has:
- **Gouji's Tower, Area Unlocks, Mystery Tapes and Characters:** each of your items with where it was hinted, or a
  **Hint** button. A hint is asked with Archipelago's own `!hint`, so it costs what it costs in the Text Client.
- **Hinted items in your world** and **Other hints for your items:** every hint about your world or your items,
  whoever asked for it, other games' players included. It stays up to date while the game is paused.
- Every section folds (click its header), and the tracker remembers which are folded.
- On the left, the Hints entry and each area count their hinted places: yellow **N for you** for your own items, blue
  **N for others** for other players'.

**Hint Points** items are filler that take the place of some refills (**Hint Points Items**, 10% of the filler by
default). Each is worth a share of a hint (**Hint Points Value**, a quarter by default). When the server's points alone
can't pay for a hint, the tracker pays the rest from them. It needs no host rights, and what it has spent is kept on the
server, so it carries over between sessions and computers.

**In the game,** a tag spot whose place holds a hinted item gets green spinning markers, and the pause map shows hinted
tag spots, souls and characters in green.

### Custom Graffiti

**Archipelago › Custom Graffiti…** puts your own pictures on the game's graffiti designs: all five sizes (SS and S
128 × 128, M 384 × 256, L 512 × 256, XL 1024 × 256), 28 designs each.
- Click a design, then **Choose picture…**, or double-click it, or drop a picture file onto it. PNG, JPEG, BMP, GIF and
  TGA work; a PNG's transparent parts stay transparent.
- **Fit** shows the whole picture; **Fill** crops it to cover the design. **Use the game's own** puts the original back.
- Then choose that design in the Garage's graffiti menu.
- Your game files are never changed: your pictures are kept in the `graffiti` folder next to the settings. Only your
  game shows them.

### Not in the game (yet)

- **Chat and Archipelago's other `!` commands:** run the Archipelago Text Client beside the game, connected to the
  same slot. Hints can be asked for in the tracker.
- **The pause screen's soul total** counts the souls you picked up as well as your Graffiti Soul items, so it can be
  higher than the items you have. The tracker and Corn show the real count.

## Reporting a problem

Open an issue, say what happened, and attach `last-run.log` and the `logs` folder (your earlier runs). They are beside
**JSRF Unleashed.exe** if you keep the settings in its own folder, and in `%LOCALAPPDATA%\JSRF Unleashed` otherwise.
Each start moves the last run into `logs` and only the newest five are kept, so send them soon after a problem.

## Building from source

- **The world:** with Python 3, run `python build_apworld.py`. The finished world is written to `dist/jsrf.apworld`.
- **The client:** [jsrf-unleashed/README.md](jsrf-unleashed/README.md) explains how it is built into JSRF Unleashed
  from your own copy of the game, and where its code is.

## Legal

This is a fan project, not affiliated with or endorsed by SEGA. Jet Set Radio Future and its characters belong to SEGA.
JSRF Unleashed is a separate project by JuMatt and its contributors; the download here is an unofficial build of it with
the Archipelago client added. No game files are included: the game is read from your own copy.

The code in this repository is released under the MIT License (see [LICENSE](LICENSE)). The download's `licences`
folder holds the licences of everything inside it.

The Archipelago logo, which the Graffiti Soul's model is drawn after and the Mystery Tape carries, is (c) 2022 Krista
Corkos and Christopher Wilson, licensed under [CC BY-NC 4.0](http://creativecommons.org/licenses/by-nc/4.0/).
`jsrf-unleashed/port/rando/rando_aplogo.h` is the logo as a texture, made by `jsrf-unleashed/aplogo.py` from
Archipelago's `data/icon.png`.
