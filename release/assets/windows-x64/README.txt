OpenChaos v{{VERSION}} (GamesDevProjects Fork)
=========

Unofficial modernization of Urban Chaos (1999, Mucky Foot Productions).

GamesDevProjects fork & community:
- GitHub:  https://github.com/GamesDevProjects/OpenChaos
- Editor (casual): https://github.com/GamesDevProjects/OpenChaos-BlockEditor
- Darcis Shield (full editor suite): https://github.com/SirSwish/Darcis-Shield
- YouTube: https://www.youtube.com/@ggamesdev
- Boosty:  https://boosty.to/gamesdev

Key features:
- Unified in-game Settings menu (accessible from both Main Menu > Options and
  Pause Menu > Settings) with 5 tabs (Video, Graphics, Controls, Audio, Game):
  live Field of View (0.75x-1.40x), optional Ultrawide aspect unlock (removes
  18:9 cap), FPS limit (30-300 or Unlimited), Render Scale, VSync, FXAA, CRT
  effect, 11 Graphics detail toggles, Control Scheme (Modern / Classic 1999),
  Key Bindings, Mouse/Gamepad sensitivity, Y-invert and stick deadzones, live
  Audio volumes (SFX, Ambient, Music), Game > About screen (version info and
  clickable project/source links), plus staged Apply & Restart in the Main
  Menu for 4 Display Modes on Windows (Borderless, Borderless (Live) for
  screenshots & live capture, Fullscreen, Windowed), independent Resolution
  (hardware modes in Fullscreen, hardware modes + presets in Windowed), and
  Language.
  Config file: %APPDATA%\OpenChaos\OpenChaos.config.json
  Tip (Win11 + NVIDIA): pick "Borderless (Live)" for live OS PrintScreen /
  Snipping Tool / Discord capture without changing driver settings, or keep
  clean "Borderless" and set "Vulkan/OpenGL present method" to "Prefer layered
  on DXGI Swapchain" in NVIDIA Control Panel.
- Key Rebinding & Authentic Classic 1999 Controls (Settings > Controls >
  Key Bindings, 3-column screen with read-only Xbox/PlayStation icons that
  replaces the removed Pause Menu Help screen): live rebinding of 24 Modern
  KBM actions (18 On-Foot + 6 independent In-Vehicle actions with decoupled
  vehicle steering, Mouse 4/5 and ISO <>| key support, context-scoped swap,
  and Reset to Defaults) plus an authentic 1999 PC Classic mode with 16
  rebindable keyboard keys (including F5/F6/F7 camera presets), tank movement,
  auto-follow camera, unified Action button, 1st-person arrow look, body-cone
  melee targeting, Enter inventory cycle, digital car steering, and combined
  brake-to-reverse pedal, with seamless gamepad hot-switching
- Native in-game Achievements system (41 curated gameplay and campaign secret
  achievements — including Bench Sit and Flying Kick — with custom Field
  Manual / PS Magazine icons, unlock chime, bottom-right unlock toast, Main
  Menu and Pause Menu browser with Current Mission filter, quicksave support,
  and cheat protection)
- Extra Mission & custom campaign pack selector (main menu), supporting both
  pack.json manifests and drop-in native .sty storyboard campaigns (Darcis
  Shield format, played on the Union City district map with clean briefings,
  custom World22..255 textures, sky.tga, soundfx.ini, .map roofs, and .prm
  overrides). Bundled with the custom Counter Strike pack (counter_strike) and
  all 63 hidden/cut retail levels (hidden_missions), with isolated saves and
  quicksaves
- In-mission quick save and load (pause menu, separate slots per level/pack)
- Localization mod support (unpack mods into localizations/, select under
  Options > Game > Language and confirm Apply & Restart; no translation is
  included)
- Restored broken/cut-off campaign cutscenes and dialogue chains (police1
  witness argument and Deeks opener, police2 rooftop ending and park lines,
  police4 basketball argument and fight, factory1 intro and fleeing cop,
  mission2 99% crime fail line, Gangorder2 rat-surrender and ending dialogue)
- Vanilla 1999 melee combat restored: deterministic combo timing (COMBO_ACCURACY
  300 ms, no random combo drops), 100% grapple throws, no grapple/arrest/block
  cooldowns, unlimited hold-back block, and fight-step attack cancels (keeping
  OpenChaos camera-relative targeting, forgiving grabs/stomps, and KICK_COMBO3
  finisher fix)

Fixes & minor improvements:
- AI firearm handling, weapon-draw ownership, playable cop arrest support, and
  HAS_DOUBLE_HEALTH custom-mission NPC health flag
- Varied looks for street pedestrians, camera-facing falling snowflakes, and
  conversation voice cutoff fix
- CLI flags: --windowed, --fullscreen, --width <W>, --height <H>,
  --extra-mission <pack_id>:<mission_id>

How to run
----------

1. Get a legal copy of Urban Chaos in any form (Steam, GOG, or a disc / disc
   image). Any localization/language version works.
2. Copy the contents of this archive into the Urban Chaos game folder,
   replacing fallen.exe (back up the original fallen.exe first if you want
   to keep the 1999 executable)
   Default location (Steam): C:\Program Files (x86)\Steam\steamapps\common\Urban Chaos\
3. Launch the game as usual via Steam, GOG, or your existing shortcut
   (fallen.exe), or run OpenChaos.exe directly

The game uses original Urban Chaos assets - they are not included in this archive.

Note: a modified game folder is fine. Mods that change game data work as
usual; mods that replace or patch the original .exe or .dll are simply not
used by OpenChaos. It's best to remove any leftover mod .dll files from the
folder, but most likely there won't be any problems even if you leave them.

Controls
--------

- Keyboard & Mouse: Modern WASD + Mouse (24 rebindable actions, Mouse 1-5) or
  Classic 1999 keyboard-only tank controls (16 rebindable keys) via
  Settings > Controls
- Xbox controller (XInput, modern analog controls with instant hot-switch)
- DualSense controller (PS5, modern analog controls with instant hot-switch)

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

OpenChaos is licensed under MIT: https://github.com/GamesDevProjects/OpenChaos/blob/gamesdev/build/LICENSE
Third-party library licenses: https://github.com/GamesDevProjects/OpenChaos/blob/gamesdev/build/THIRD_PARTY_LICENSES.md

Based on (historical sources)
-----------------------------

- Upstream OpenChaos by UltimaBeaR: https://github.com/UltimaBeaR/OpenChaos
- Original 1999 source by Mike Diskett: https://github.com/dizzy2003/MuckyFoot-UrbanChaos
