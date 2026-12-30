# Changelog

## v1.11a: Play Offline, health and spray can upgrades, Android (JSRF Unleashed 0.6.11-ap6), 2026-12-29

### Android
- JSRF Unleashed with the client built in now comes for Android too:
  `JSRF-Unleashed-Archipelago-0.6.11-ap6-android-arm64.apk`, the app **JSRF Archipelago** (Android 10 or newer, 64-bit).
  It installs beside JSRF Unleashed.
- Everything is under the settings gear > Archipelago: Connect, Play offline, the tracker and Custom Graffiti (both
  full-screen over the game, which keeps running), Use this save and Disconnect. The Connect screen opens by itself the
  first time. Secure (wss) connections use Android's own trusted certificates.

### Play Offline
- Archipelago > Play Offline... (Android: settings > Archipelago > Play offline...) makes a seed for JSRF alone, in the
  game, with the apworld's options and rules, checked beatable. No server or other players. The tracker and its hints
  work offline: each check earns 1 point, a hint costs 10% of the seed's locations, and Hint Points items add their
  share.

### Health and spray cans
- Every character has the same max health (110) and spray cans (30), the game's own, so who you play is only a look.
- Two new options in an Upgrades panel, both off by default:
  - Progressive Health: you start with 10% of your health (11), and 4 Progressive Health items take you to 28, 55, 83,
    then 110. The whole health bar is 110 for everyone: your max is its dark part and the rest shows grey until you
    unlock it. You only count as hurt (the tired moves and the warning) below a fifth of your max, so full health at a
    low max isn't "low health". Each one also heals you by what it adds.
  - Progressive Spray Cans: you start able to hold 10 cans, and 9 Progressive Spray Cans items each add 10: 20, 30,
    40 ... 90, then 99. The HUD's can icon turns green at your new max as soon as one arrives, not only after
    the next area or race.
- Both are useful items, out of logic. The tracker's header shows your health and spray can capacity and how many
  upgrades you have.

### Other
- The old external client (**JSRF Client** in the Archipelago Launcher) is gone from the apworld: play with the client
  built into JSRF Unleashed.
- The Graffiti Soul is smaller: about the size of the game's own soul without its antennas.
- The program and Android app icon is blue: the same art with a blue background instead of the red one.
- A recruit you've beaten (Rhyth, Boogie, Cube, Jazz, Soda) no longer waits in their area again after a game over. The
  game only remembered the win in the save, so dying before saving brought the challenge back; the client now keeps every
  recruit whose check is done marked as beaten.

## v1.10a: hints, Hint Points, Archipelago souls and tapes (JSRF Unleashed 0.6.11-ap5), 2026-12-27

### Hints in the tracker
- The tracker has a Hints page. Its entry on the left shows your hint points and what a hint costs.
- Ask for a hint on your Gouji's Tower Unlock, Area Unlocks, Mystery Tapes and characters (in that order, each in its
  own section). The tracker asks with Archipelago's own `!hint`, so a hint costs what it costs in the Text Client.
- It lists every hint about your items or your world, whoever asked for it (other games' players too), and stays up to
  date while the game is paused. Each area lists its hinted places.
- Every section can be folded, and the tracker remembers which are. On the left, the Hints entry and each area count
  their hinted places: yellow for your own items ("1 for you"), blue for other players' ("2 for others"). Other players
  show under the names they play under in the room.

### Hint Points
- A new filler item, Hint Points. It takes the place of some refills, so the number of filler items stays the same.
  - Each one adds a share of a hint (Hint Points Value, default a quarter) to your hint points in the tracker, on top
    of the points Archipelago's server gives for your checks.
  - When the server's points alone can't pay for a hint on one of your own items, the tracker pays the rest from these.
    It makes the hint with Archipelago's CreateHints, which needs no host rights and costs no server points. What it has
    spent is kept on the server, so it carries over between sessions and computers.
- New options in a Multiworld panel: Hint Points Items (percent of the filler left after traps, default 10) and Hint
  Points Value (percent of a hint per item, default 25).
- Slot data now lists where your Area Unlocks, Mystery Tapes, Gouji's Tower Unlock and characters are (for those
  hints). The tracker shows nothing from it until you spend a hint.

### Hints in the game
- Tag spots whose place holds a hinted item show green spinning markers in the level.
- On the pause map, hinted tag spots, Graffiti Souls and characters are drawn in green. Hinted tag dots are drawn on
  top, so a row of dots can't hide them.

### Archipelago items in the game
- Every Graffiti Soul lying in a level is now the Archipelago logo: six balls in a ring in its colours, as see-through
  as the game's soul and spinning the way it does.
- Once you are connected, a soul's glow shows what it holds: plum for a progression item, blue for a useful one, the
  game's white for anything else (traps aren't given away) or once it has been found. The client asks the server what
  the souls hold when it connects, without making hints.
- Mystery Tapes carry the actual Archipelago logo in place of their red question mark, on both faces.
- Both are done by handing the game a changed `Media\Misc\Misc.dat` as it reads it at start-up. Your game files stay
  as they are; the game's cache copy of the file is padded with zeros to the new size.
- The Archipelago logo is (c) 2022 Krista Corkos and Christopher Wilson, CC BY-NC 4.0 (credited in the download's
  licences folder).

### Fixed
- Custom Graffiti: clicking a design in the window did nothing, so the designs couldn't be picked.
  The grid's scroll area was answering clicks before the designs under it. Double-clicking a design and dropping a
  picture onto one were hit the same way: a dropped picture went to the design already picked. In v1.9a too.

### Compatibility
- Use this apworld with the 0.6.11-ap5 download. A seed from v1.9a still plays on it (the client warns that the
  release differs, and the seed has no Hint Points items). Older downloads ignore Hint Points items.

## v1.9a: Auto Boost, Custom Graffiti and crash fixes (JSRF Unleashed 0.6.11-ap4), 2026-12-27

- A seventh trap, Auto Boost: you boost off (the game's own boost, as if you had pressed B) and burn 10 spray cans, or
  all of them if you have fewer. It boosts even with no cans. Trap Mix now splits between seven kinds; with 7 or more
  traps, every trap shows up at least once.
- Custom Graffiti: **Archipelago › Custom Graffiti…** puts your own pictures on any of the game's graffiti designs (five
  sizes, 28 designs each; PNG, JPEG, BMP, GIF or TGA; Fit or Fill). The game reads them in its own formats, and your
  game files are never changed.
- Fixed: the crash after the credits that follow Gouji. The game adds 1 to the story chapter when the credits end, and
  the client keeps the chapter at 9 for Roboy's Test Runs, so the game went looking for a chapter 10. The chapter is now
  8 while the credits run, and the game takes its own way into the free-skate chapter.
- Fixed: the crash after swapping to a character by talking to them in the Garage (seen with Love Shockers). The game
  asked for a stage that isn't on the disc; in the free-skate Garage such a request now gets the Garage's own stage.
- Fixed: a crash while scrolling quickly through the character select. The game reads a little past memory it has just
  freed, and the engine now makes freed memory read-only instead of off-limits.
- The tracker no longer says "Not connected" while the game is paused or loading. It says "Waiting for the game" and
  keeps showing what it had.
- The setup guide and the game page inside the apworld now describe the built-in client.
- To report a problem, send `last-run.log` and the `logs` folder.
- Use this apworld with the 0.6.11-ap4 download. The v1.8a files also carry the label 1.9a inside, so the version check
  can't tell them apart: update both.

## v1.8a: traps (JSRF Unleashed 0.6.11-ap3), 2026-12-22

- Six trap items: Spray Can Spill (drop half your spray cans), Death's Door (health down to 1), Leaky Cans (20 s: cans
  you pick up don't count), Backwards Day (15 s: left and right swapped), Butterfingers (15 s: jump and spray swap
  buttons) and Speed Limit (15 s: top speed capped, no boost). None can cause a game over or a Death Link.
- New options in a Traps panel: Traps By (Percent of Filler or Set Number), Trap Percent and Trap Count (both default
  0: no traps), and Trap Mix: Equal (an even split between the six kinds) or Random Weights (a random weight for
  each trap per seed, no trap more than a third of the traps, the mix listed in the spoiler). With 6 or more traps,
  every trap shows up at least once.
- The built-in client sets a trap off once you have been skating in an area for a moment, one at a time, and only once
  (a restart or reconnect doesn't repeat it).
- Quieter notices: no more "Graffiti Soul N: check sent" or "Check: ..." lines for your own checks. What a check held
  still shows ("You found your own ...", "You sent ... to ..."), and so do checks held until an area's Unlock.
- Seeds from this apworld warn when played on an older download (0.6.11-ap2 and before ignore traps). Its files carry
  the label 1.9a inside.

## Built-in client for JSRF Unleashed, alpha 2 (0.6.11-ap2), 2026-12-21

New download: `JSRF-Unleashed-Archipelago-0.6.11-ap2-windows-x86_64.zip`. For seeds from the apworld v1.0a, as before.

- A tracker window: Archipelago › Tracker… or F4. It shows the goal's progress, then every area with how many checks you
  can get now and how many are left, and the selected area's checks: green when your items let you get them (the
  apworld's own rules), red with the reason when not yet, amber when found but waiting for an Unlock, grey when done.
  Graffiti Souls and Street Challenges show their soul number. All / Can get now, Hide done, Always on top. It runs
  beside the game, updates by itself, and remembers its place.

## Built-in client for JSRF Unleashed, alpha 1 (0.6.11-ap1), 2026-12-20

A Windows download, `JSRF-Unleashed-Archipelago-0.6.11-ap1-windows-x86_64.zip`: JSRF Unleashed 0.6.11 with the client
built in. Unzip, point it at your game, connect. Its source is in the new folder `jsrf-unleashed/` (see its README). For
seeds from the apworld v1.0a.

- Connect from the game's own Archipelago menu (Connect, Disconnect, Use This Save). No client runs beside the game.
- The external client's checks, items, held checks, Corn's talks and Tower question, Test Runs, Mystery Tape items,
  Death Link (a retried rival battle counts as lost), the save guard, and progress put back after a game over.
- Notices drawn into the game's picture, so they show in full screen. They use the game's own lettering, with item names
  in the Archipelago Text Client's colours, and also show the items you send to other players. Starting items and items
  given by the server get their colour from the apworld.
- Until it has been connected once, a notice points to Archipelago › Connect…. A seed made with another apworld release
  gets a warning, as with the external client.
- Not yet: the `/goal`, `/unlocks`, `/tapes` and `/checks` commands; the pause screen's soul total; platforms other
  than Windows.

## v1.0a (alpha), 2026-11-19

First public alpha.

- Areas locked behind Unlock items, with the Garage as the hub. Skating into a locked area sends you back to the Garage.
- Checks: 40 level Graffiti Souls, 65 Street Challenge souls, 13 Mystery Tapes, 3 rival gang battles, 5 recruits
  (17 with the Test Run characters), 39 Jet ranks, and 573 graffiti tag spots (optional).
- Items: area Unlocks, characters, Mystery Tape items, Graffiti Soul items, Gouji's Tower Unlock, Spray Can and Health
  refills.
- Goals: Defeat Gouji (Tower requirements: Graffiti Soul items, and optionally tag spots and Street Challenges) or
  Jet Ranks (1-39).
- Corn explains the starting area on a New Game and asks before Gouji's Tower; in a Jet Ranks seed he tracks your Jets.
- Item notices on the game screen in the game's own font. They stay with the game window: a window placed over the game
  covers them, and they hide while the game is minimized.
- The pause screen's Graffiti Soul total shows the Graffiti Soul items you've received.
- The client warns when a seed was made with a different release.
- After a game over sends you to the main menu, a New Game works as usual (Corn's talk leads to the free-skate Garage),
  and the client puts back the progress you made in this seed's game that the save lost: Graffiti Souls, Street
  Challenges, Mystery Tapes, rival gang wins, Jet ranks and graffiti tags (the tags of the area you are in come back once
  you leave it). Restored tags stay sprayed when you skate into their area, where the game would otherwise wipe some of
  them the first time it loads after a New Game. Checks marked done by another world's collect or by a release are never
  put back, so they can't count toward Gouji's Tower or the Jet Ranks goal.
- The Future Site of Rokkaku Expo Stadium: Jazz's recruit check now carries its name ("The Future Site of Rokkaku Expo
  Stadium - Jazz Joins"), and the stadium's save point tag is a new tag check. Both need the 99th Street Unlock. New
  seeds are needed for the new check.
- Picking up a Mystery Tape can no longer leave you stuck in the pickup animation. The game now records the pickup
  itself and removes the tape, even when the client isn't watching at that moment.
- No more false "Stage ... is not mapped to an area yet" message while a level loads: a stage value read mid-load that
  isn't a real stage is ignored.
- Installs of JSRF Unleashed that are not portable (cache in %LOCALAPPDATA%\JSRF Unleashed, or the game in another
  folder) now work: the client finds the game and the engine's cache from JSRF Unleashed's own settings and log, so
  Corn's talks and Tower question, the Garage and the Mystery Tape missions take effect. Before, a Mystery Tape whose
  item had arrived did not appear in its level, and Corn had only his normal lines.
- A Mystery Tape picked up while the client wasn't watching now still sends its check.
- The client checks its game files each time you change areas and writes them again if the game replaced them (the game
  throws a cached file away when an earlier cache write was cut short).
- Death Link (option, off by default): going down (health out) or losing a rival gang battle sends a death; a death
  from someone else is a game over, the game's own way. Deaths that arrive in the Garage wait until you skate into an
  area.
- After a game over, whether you Continue or start a New Game, the client now puts back everything you did in this seed,
  including checks still held for a locked area and Mystery Tape pickups.
- With Corn received as a character, he no longer also stands at his crew spot with his normal line: the only Corn in
  the Garage is the one who talks about Gouji's Tower.
- Option names, tooltips, defaults and the Options Creator's panels now live in one file, `jsrf/options_layout.json`,
  read when the world loads: rearranging or rewording the options no longer means touching the code. The Include
  Graffiti Tags tooltip no longer runs past the tooltip's edge.
- New options layout: Goal and Death Link sit in the first panel (Game Options); the Gouji's Tower requirements and
  Jet Ranks Needed are in a panel called Goal. New defaults: graffiti tags on, 150 Graffiti Soul items, 50% of them
  needed for Gouji's Tower (75). With tags off the soul items are lowered to what fits, as before.
