# Feature flags — cut and experimental features

Runtime flags for functionality that differs from the original release.

In GamesDevProjects fork builds (`gamesdev/build`), the released `ext_*` flags are enabled in `new_game/src/feature_flags.cpp` while `cut_bats` stays OFF. Core remaster features added under the cohesive remaster policy — such as KBM key rebinding, Classic 1999 Controls, Pause Menu `Help` removal, and `Settings → Game → About` — ship directly without adding new `ext_*` flags.

## Flag categories

- **`cut_*`** — cut content: the code exists in the pre-release sources but is disabled (commented out, under `#ifdef UNUSED`, or otherwise deactivated). Absent from the final PC release.
- **`ext_*`** — extended content: added by OpenChaos, did not exist in the original. New features on top of the original game.

## How to enable

Change the value in `new_game/src/feature_flags.cpp` and rebuild.
In the future (stage 13) — a settings UI for enabling experimental features without recompiling.

## Files

- `new_game/src/feature_flags.h` — flag declarations (struct FeatureFlags)
- `new_game/src/feature_flags.cpp` — default values (`cut_*` OFF; released fork `ext_*` ON on `gamesdev/build`)

---

## Cut flags (cut content)

### `cut_bats` — Bats

Bats are cut enemies. Their spawn code was disabled by MuckyFoot in the pre-release sources (`#ifdef UNUSED`). Absent from the final PC release.

**Where they appear:** the Stern Revenge mission (playing as Roper with a shotgun, the graveyard) — 23 bats, 5 flocks across the whole map, including the graveyard right at the start. They may also appear in other missions.

**Behavior when enabled:** bats fly around the level in flocks, bite (without a bite animation), and attack the player. They can be shot and killed, and the death animations work.

**Problems:** the textures are placeholders. The model is passable, but at the very least custom textures are needed. The model may also need work.

**Where in the code:** `new_game/src/missions/eway.cpp` — `EWAY_create_animal`, case `EWAY_SUBTYPE_ANIMAL_BAT`. AI/rendering logic is in `bat.cpp`.

**What's needed for a full enable:**
- Custom textures for the bat model (the current ones are placeholders)
- Testing on all missions where bats are placed in the data
- Balancing (if needed)

**Discovered:** 2026-04-11, during an ASan run on Stern Revenge. ASSERT(0) was crashing on mission load.

---

## Ext flags (extended content)

### `ext_in_mission_saves` — In-mission quick save / quick load

The original game saves only campaign progress between missions; its in-mission save code never worked. This flag adds a quick save inside a mission.

**Behavior when enabled:** the pause menu gets **Save game** and, when this level has a quick save, **Load game**; the level-failed screen offers **Load game** when the quick save matches your current campaign progress. One quick save per level, written to the user folder next to the campaign slots (`saves/quicksave_<level>.sav`). Saving is allowed on foot, outside a fight, when no enemy is engaged with the player and outside cutscenes; otherwise the pause menu shows one line saying why. Loading reloads the level and puts every gameplay system back where it was. The menu items use the game's translated strings; the messages are English, and a localization mod (`ext_localization_mods`) can translate them. No key or button is bound; quicksaves remain Pause Menu-only.

**What a load does not restore** (by design): sound and music (they restart), purely visual effects (particles, sparks, debris, decals, screen fades, on-screen text), and the random-number stream.

**With the flag off** (the default) the feature is inert: no menu item, no file, no key. One related change is not behind the flag: a mission restart now stops sound and music before the reload, because a playing voice holds a raw `Thing*` that the reload invalidates.

**How to enable:** set `.ext_in_mission_saves = true` in `new_game/src/feature_flags.cpp` and rebuild. There is no config key.

**Where in the code:** `new_game/src/missions/quicksave.h`, `quicksave.cpp`, `quicksave_format.h`. Design and limits: [docs/topics/in_mission_saves.md](docs/topics/in_mission_saves.md).

---

### `ext_localization_mods` — Localization mods

Translated game text from a mod folder `localizations/<name>/`, without replacing any game file: a mapping table keyed by the English text, optional fonts for bytes 128 and up, and optional voice and video overrides.

**Behavior when enabled:** Options gets a `Language` item, and the mod named by `localization.mod` in `OpenChaos.config.json` loads at startup. The `localizations/` folders are scanned once per session, at startup if the config names a mod and otherwise the first time the Options screen opens, and the config key is read only at startup, so a folder added or a key edited while the game runs is picked up at the next start. With no mod selected the only difference from a build with the flag off is that menu item.

**Behavior when disabled:** no folder is scanned, no mod is read even if the config names one, the menu item is absent, and all text and menus are identical to a build without the feature.

**Problems:** a broken mod never blocks the game: it prints one line to `stderr` and the game runs in English. Only CP1251 is supported as a target codepage. Right-to-left scripts and multi-byte encodings are not supported.

**Where in the code:** `new_game/src/localization/`, called by one-line hooks.

**How to make a mod:** [docs/topics/localization_mods.md](docs/topics/localization_mods.md). Config key: [CONFIG_REFERENCE.md](CONFIG_REFERENCE.md).

---

### `ext_dialogue_fixes` — Cutscene & dialogue fixes

Restores broken and cut-off scripted cutscenes, conversations, and dialogue chains across campaign and custom missions without altering `EWAY_Way` layout or quicksave compatibility.

**Behavior when enabled:** holds referenced `PERSON_USED + MESSAGE + STAY_WHILE` waypoints until both their display timer and voice line (plus 500 ms tail and grace ticks) finish; prevents dependent/overlapping conversations from cutting off active conversations; prevents same-tick cutscene message collapse and defers non-cutscene `STAY_ALWAYS` messages while speech is busy; holds the won/lost overlay delay timer during active foreground conversations; falls back to `./talk2/<level>.ucm <id>.wav` (e.g. `e3.ucm 66.wav`) when the primary file is absent; and applies guarded load-time mission graph fixups for `police2.ucm`, `mission2.ucm`, and `Gangorder2.ucm`.

**Behavior when disabled:** all hooks are no-ops and waypoint/dialogue behaviour matches the pre-change engine.

**Where in the code:** `new_game/src/missions/dialogue_fixes.h`, `dialogue_fixes.cpp`, called by compact hooks in `eway.cpp`, `elev.cpp`, and `gamemenu.cpp`.

---

### `ext_extra_missions` — Extra Missions & custom campaign packs

Adds the **Extra Mission** selector in the Main Menu for `pack.json` manifests (such as `hidden_missions` and `counter_strike`) and drop-in native `.sty` storyboard campaigns with isolated saves and quicksaves.

**Where in the code:** `new_game/src/missions/extra_missions*`. Guide: [docs/topics/extra_missions.md](docs/topics/extra_missions.md).

---

### `ext_achievements` — In-game Achievements system

Adds 41 curated gameplay mechanics (13, including Bench Sit `"Let the World Wait"` and Flying Kick `"Airborne Assault"`) and campaign secret (28) achievements with UCPD Field Manual / PS Magazine atlas icons, unlock toasts, Main Menu / Pause Menu browser, quicksave support, cheat protection, and localization mod support.

**Where in the code:** `new_game/src/achievements/`.

---

### `ext_settings_menu` — Unified Settings Menu, Key Bindings, FOV & About

Replaces Main Menu `Options` and adds Pause Menu `Settings` with a 5-tab UI (**Video**, **Graphics**, **Controls**, **Audio**, **Game**), live Field of View and Ultrawide controls, canonical display modes with staged **Apply & Restart**, **Control Scheme** (**Modern** / **Classic 1999**) and 3-column **Key Bindings** sub-view (with read-only Xbox/PlayStation icons), and the **Game → About** screen.

**Where in the code:** `new_game/src/settings/` and `new_game/src/keybinds/`. Guides: [docs/topics/settings_menu.md](docs/topics/settings_menu.md), [docs/topics/controls_and_keybinds.md](docs/topics/controls_and_keybinds.md).
