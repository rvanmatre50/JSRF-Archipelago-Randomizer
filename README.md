# Jet Set Radio Future for Archipelago

An [Archipelago](https://archipelago.gg) world and client for Jet Set Radio Future, played on JSRF Unleashed for Windows.

**Current release: v1.0a (alpha).**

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

**Items:** an Unlock item for each area, every character, Mystery Tape items (an area's Street Challenges open with its
tape), Graffiti Soul items, Gouji's Tower Unlock, and Spray Can / Health refills as filler.

**Goals:** defeat Gouji in Gouji's Tower, or earn a set number of Jet ranks on Roboy's Test Runs.

**Death Link** (optional): going down or losing a rival gang battle takes everyone with Death Link down, and their deaths
knock you out. The client puts back your progress after the game over.

The client runs beside the game. It sends your checks, hands you your items, turns you back from areas you haven't
unlocked, has Corn tell you what's going on, and shows the items you receive on the game screen.

## Requirements

- [Archipelago](https://github.com/ArchipelagoMW/Archipelago/releases/latest) 0.6.8 or newer
- JSRF Unleashed 0.6.10 on Windows, set up with your own copy of Jet Set Radio Future

## Installing

1. Download `jsrf.apworld` from this repository's **Releases** page.
2. Put it in the `custom_worlds` folder of your Archipelago install, or use **Install APWorld** in the Archipelago
   Launcher.
3. Follow the [setup guide](jsrf/docs/setup_en.md) to make your options file and connect.

The [game page](<jsrf/docs/en_Jet Set Radio Future.md>) explains the checks, items and goals in more detail.
[`Jet Set Radio Future.yaml`](<Jet Set Radio Future.yaml>) is an example options file with every option at its
default; the Options Creator in the Launcher makes the same file.

## Client commands

| Command | What it shows or does |
| --- | --- |
| `/goal` | Your goal and how far along you are |
| `/unlocks` | Which areas are open, and checks held for areas still locked |
| `/tapes` | Which Mystery Tape items you have |
| `/checks` | Whether the loaded save is tied to your seed, and how many checks of each kind are done |
| `/usesave` | Ties the loaded save to your seed |

## Built-in client for JSRF Unleashed (alpha)

There is also an early version of the client built into JSRF Unleashed itself. You connect from the game's own
**Archipelago** menu, with no client running beside the game, and its item notices show in full screen too. It has a
tracker window (F4) that shows which checks your items let you get now.

1. Download `JSRF-Unleashed-Archipelago-0.6.11-ap2-windows-x86_64.zip` from this repository's **Releases** page and
   unzip it anywhere.
2. Run **JSRF Unleashed.exe**. The first time, it asks where to keep its settings and where your game is (the folder
   with `default.xbe`, or your disc image, which it unpacks once).
3. **Archipelago › Connect…**, enter the server, your slot name and the password, then start a New Game in an empty
   save slot.

It needs only your own copy of the game: no JSRF Unleashed install beforehand, no separate client. More, and how to
build it yourself: [jsrf-unleashed/README.md](jsrf-unleashed/README.md).

## Building from source

With Python 3 installed, run:

```
python build_apworld.py
```

The finished world is written to `dist/jsrf.apworld`.

## Reporting a problem

Open an issue and attach two files: the newest `JSRFClient_*.txt` from Archipelago's `logs` folder, and `last-run.log`
from your JSRF Unleashed folder.

## Legal

This is a fan project, not affiliated with or endorsed by SEGA. Jet Set Radio Future and its characters belong to SEGA.
JSRF Unleashed is a separate project by its own authors. No game files are included: the client reads what it needs from
your own copy of the game while it runs.

The code is released under the MIT License (see [LICENSE](LICENSE)).
