OpenChaos v{{VERSION}}
=========

Unofficial modernization of Urban Chaos (1999, MuckyFoot Productions).
https://github.com/UltimaBeaR/OpenChaos

This is the GamesDevProjects build of OpenChaos:
https://github.com/GamesDevProjects/OpenChaos
It adds features we develop for OpenChaos:
- Extra Mission & custom campaign pack selector (main menu), bundled with all
  63 hidden/cut retail levels, automatic .ucm metadata inspection, parent-based
  progression, isolated saves/quicksaves, and pack-local asset/voice overlays
- in-mission quick save and load (pause menu)
- localization mod support (Options > Language; no translation is included)
- varied looks for street pedestrians
- camera-facing falling snowflakes and conversation voice cutoff fixes
- restored broken/cut-off campaign cutscenes and dialogue chains (police1
  witness argument and Deeks opener, police2 rooftop ending and park lines,
  police4 basketball argument and fight, factory1 intro and fleeing cop,
  mission2 99% crime fail line, Gangorder2 rat-surrender and ending dialogue)
- vanilla 1999 melee combat restored: deterministic combo timing (COMBO_ACCURACY
  300 ms, no random combo drops), 100% grapple throws, no grapple/arrest/block
  cooldowns, unlimited hold-back block, and fight-step attack cancels (keeping
  OpenChaos camera-relative targeting, forgiving grabs/stomps, and KICK_COMBO3
  finisher fix)
- CLI flags: --windowed, --fullscreen, --width <W>, --height <H>,
  --extra-mission <pack_id>:<mission_id>

How to run
----------

1. Get a legal copy of Urban Chaos in any form (Steam, GOG, or a disc / disc
   image). Any localization/language version works.
2. Copy the contents of this archive into the Urban Chaos game folder
   Default location (Steam): C:\Program Files (x86)\Steam\steamapps\common\Urban Chaos\
3. Run OpenChaos.exe from the game folder

The game uses original Urban Chaos assets - they are not included in this archive.

Note: a modified game folder is fine. Mods that change game data work as
usual; mods that replace or patch the original .exe or .dll are simply not
used by OpenChaos. It's best to remove any leftover mod .dll files from the
folder, but most likely there won't be any problems even if you leave them.

Controls
--------

- Keyboard
- Xbox controller (XInput)
- DualSense controller (PS5)

Issues
------

Report bugs at: https://github.com/GamesDevProjects/OpenChaos/issues

Legal
-----

Urban Chaos is a trademark of My Little Planet Ltd.
Original game (c) 1999 Mucky Foot Productions Ltd.
This project is an unofficial fan-made modernization and is not affiliated
with or endorsed by My Little Planet Ltd.
Game assets are not included - a legally obtained copy of Urban Chaos is required.

Licenses
--------

OpenChaos is licensed under MIT: https://github.com/UltimaBeaR/OpenChaos/blob/main/LICENSE
Third-party library licenses: https://github.com/UltimaBeaR/OpenChaos/blob/main/THIRD_PARTY_LICENSES.md
