# Proxy Menu

A story-mode mod menu for **GTA VI 1.0.2.1** (build 1794606036) on PC, running under the
[Vodka](https://github.com/skuza-oss/vodka) emulator and its built-in mod loader.
Based on CocoGameOver Menu 2.4.3 and ScriptHook VI. Menu in **English and German**.

> **Story mode and offline only.** The ScriptHook VI core under the menu switches every plugin
> off as soon as it detects an online session. The menu has no online features of any kind.

*[Deutsch weiter unten](#deutsch)*

![Design mockup of the vehicle spawner (not an in-game screenshot)](design/proxy_menu_spawner.png)
<sub>Design mockup, not an in-game screenshot.</sub>

## Features

- **New design**: 5 colour themes, menu on the left or right, adjustable size, array list of active modules.
- **Vehicle spawner** by class, with a preview: the selected car stands exactly where it will spawn, plus a live
  camera window next to the menu. Favourites, recently spawned, get in right away, replace your old car, invincible.
- **Saved cars**: sit in your tuned car, save it, and spawn it again any time with every part
  (paint, wheels, windows, neon, liveries, body, performance). Up to 50 cars. *(Tuning needs ViceHook.)*
- **Misc**: bring your last car, call a saved car (like the phone's garage app before it unlocks).
- **Workshops**: spawned cars lose their tracker and belong to you, so workshops let you in.
  Teleport with the car to the workshop that fits its class.
- **Auto flip** and a flip button/hotkey. **Horn boost** (soft / kick / rocket).
- **Money**: add, set or take off cash; add or set BuckMe; cash and BuckMe locks; **Free Shopping**.
  The game's own limits apply: cash at most $20,000, BuckMe up to the account's limit, BuckMe can only go up.
- **Story & missions**: mission mode (godmode, never wanted, ammo …), pass missions, jump to chapters or missions,
  complete the story. *(Needs ViceHook.)*
- **Teleports**: waypoint, named workshops, airports, military, police, landmarks, clubs, 8 own places, no-clip.
- Player, weapons, world (time, slow motion, weather, traffic), camera & look, outfits, stashes, NPCs & objects.

Options marked **EXP** are not confirmed in game yet (Settings > unlock experimental options).

## Install

1. Download `ProxyMenu-Vodka-vX.Y.zip` from [Releases](../../releases) and unzip it.
2. Either double-click `INSTALLIEREN.cmd` (finds Vodka and copies everything), or open the Vodka launcher >
   Mods > Open folder and copy the **contents** of the package's `mods` folder there.
3. Start the game and press **F4** (controller: RB + d-pad left).

Optional: [ViceHook](https://github.com/0x000NULL/vicehook) in the same `mods` folder for the story tools and
saved-car tuning. Everything else works without it.

Settings (`proxy.ini`), outfits and saved cars stay when you update. `DEINSTALLIEREN.cmd` removes the menu and
backs your settings up to `mods-sicherung` first.

**Back up your save** before using the story tools: they can't be undone and the game autosaves.

## Build from source

Needs Visual Studio 2022 (or the free Build Tools) with C++ and the C++ CMake tools. Then double-click
`BAUEN.cmd`. Everything is built from this folder (no downloads); the finished package lands in `ausgabe/`.

```
src/                 the menu (proxy_menu.cpp), money (proxy_wallet.*), story table, Vodka loader
third_party/         ScriptHook VI (with Proxy Menu changes, see ORIGEN.txt), Dear ImGui, MinHook
paket/               install scripts and readme that go into the release zip
werkzeuge/bauen.ps1  build and pack script
```

## Credits and licences

Proxy Menu is free software under the **GNU GPL v3.0** (see [LICENSE](LICENSE)).

- **CocoGameOver Menu 2.4.3** by CocoGameOver (GPL-3.0): the base of this menu.
- **ScriptHook VI** (GPL-3.0): plugin core and trainer engine.
- **Kerosene**, © 2026 ACDevkit and the Kerosene contributors (MIT): money functions, tracker removal,
  teleport landing, place data. With thanks to their sources: KillianG (gta6-mod-sdk), letilav0 (VISE),
  worldsmith, woxa99, realKarasu, Storm.
- **ViceHook**, © 2026 Ethan Aldrich (MIT): story flow, story mission list, vehicle parts.
- **Place positions**: "GTA VI Landmarks Data" by gtadb.org and contributors (CC BY 4.0), https://map.gtadb.org.
- **Dear ImGui** (MIT), **MinHook** (BSD-2-Clause).

Full licence texts: [LICENSE](LICENSE), [paket/LIZENZEN-DRITTE.txt](paket/LIZENZEN-DRITTE.txt) and the
licence files in `third_party/`.

GTA VI is a trademark of Rockstar Games / Take-Two Interactive. This project is not affiliated with them.

---

## Deutsch

Story-Modus-Menü für **GTA VI 1.0.2.1** auf dem PC unter dem Vodka-Emulator (Vodkas eigener Mod-Loader).
Basiert auf CocoGameOver Menu 2.4.3 und ScriptHook VI. **Nur Story-Modus, nur offline.**

**Installieren:** Zip unter [Releases](../../releases) laden, entpacken, `INSTALLIEREN.cmd` doppelklicken
(oder den Inhalt von `mods` in Vodkas mods-Ordner kopieren). Im Spiel **F4** drücken.
ViceHook (optional) im selben Ordner schaltet die Story-Werkzeuge und das Tuning der gespeicherten Autos frei.

Alles Weitere (Steuerung, Funktionen, Grenzen des Spiels) steht in [paket/LIESMICH.txt](paket/LIESMICH.txt),
die auch im Release-Zip liegt.

**Selbst bauen:** Visual Studio 2022 Build Tools mit C++ und CMake, dann `BAUEN.cmd` doppelklicken.

**Fehler melden:** Bitte ein Issue aufmachen und `mods\shvi\shvi.log` anhängen.
