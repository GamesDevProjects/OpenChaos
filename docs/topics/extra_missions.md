# Extra Missions and Custom Campaign Packs

Documented: 2026-12-17

The **Extra Mission** selector in the main menu lets players launch standalone mission collections (such as the bundled 63 cut and hidden retail levels) and community-made custom campaigns without touching the vanilla campaign map or vanilla saves.

The feature is gated by the compile-time flag `ext_extra_missions` (`new_game/src/feature_flags.cpp`, enabled in GamesDevProjects builds).

## Two ways to build a custom campaign

1. **`pack.json` manifest** — lightweight JSON format for custom mission lists, `parent`-based progression, and simple packs (works well with our casual [OpenChaos Block Editor](https://github.com/GamesDevProjects/OpenChaos-BlockEditor)).
2. **Native `.sty` storyboard campaign (Urban Chaos / Darcis Shield format)** — drop a standard Urban Chaos mod folder containing `data/urban.sty` (or any `*.sty`) directly into `mission/<pack_id>/` with **no `pack.json` required**. Campaigns built with the full-featured [Darcis Shield](https://github.com/SirSwish/Darcis-Shield) editor suite play on the native Union City district map with clean briefings, custom texture worlds (`World22..World255`), `soundfx.ini`, `.map` roofs, and custom `.prm` objects.

## Folder layout and discovery

Each pack is a subfolder of `mission/` containing either a `pack.json` manifest or a `.sty` storyboard (`data/urban.sty`, `urban.sty`, or a `*.sty` in `data/` or the pack root). The engine scans two locations:

1. User data folder: `<USERDATA>/mission/<pack_id>/` (`%APPDATA%\OpenChaos\mission\` on Windows, `~/Library/Application Support/OpenChaos/mission/` on macOS, `~/.local/share/OpenChaos/mission/` on Linux).
2. Game install folder: `./mission/<pack_id>/`.

If both contain a pack with the same `<pack_id>`, the user data folder wins. Folder names must be a single path segment of at most 64 bytes without `/`, `\`, `:`, `.`, or `..`.

Example layout for a custom campaign:

```text
mission/
  hidden_missions/
    pack.json
  my_campaign/
    pack.json
    levels/
      m1.ucm
      m2.ucm
    data/
      custom_map.iam
      custom_map.lgt
    text/
      custom_citsez.txt
    talk2/
      m1.ucm10.wav
      brief_m1.wav
```

## Pack manifest (`pack.json`)

UTF-8 JSON, up to 512 KB:

```json
{
  "schema_version": 1,
  "title": "My Custom Campaign",
  "author": "Author Name",
  "description": "Two-mission test campaign.",
  "order": 20,
  "save_progress": true,
  "carry_stats": true,
  "starting_stats": {
    "strength": 0,
    "constitution": 0,
    "skill": 0,
    "stamina": 0
  },
  "missions": [
    {
      "id": "m1",
      "parent": -1,
      "file": "levels/m1.ucm",
      "title": "First Shift",
      "briefing": "Patrol the docks and clear out the ambush.",
      "briefing_voice": "talk2/brief_m1.wav",
      "music_mode": "default"
    },
    {
      "id": "m2",
      "parent": "m1",
      "file": "levels/m2.ucm",
      "title": "Second Shift",
      "briefing": "Follow the lead to the warehouse.",
      "notes": "Unlocks after completing First Shift."
    }
  ]
}
```

### Pack-level fields

| Field | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `schema_version` | int | no | `1` | Manifest version (values > 1 are rejected). |
| `title` | string | yes | | Display name in the pack selector. |
| `author` | string | no | `""` | Creator name shown in the pack info panel. |
| `description` | string | no | `""` | Short summary shown in the pack selector. |
| `order` | int | no | `100` | Ascending sort priority in the pack list. |
| `save_progress` | bool | no | `true` | Persist completed missions (and stats) to `saves/missions/<pack_id>.json`. |
| `carry_stats` | bool | no | `true` | Carry Darci/Roper stat gains across missions in this pack (isolated from vanilla). |
| `show_metadata` | bool | no | `false` | When `true`, shows the live `.ucm` metadata inspector panel on the briefing screen (useful for cut/test collections like `hidden_missions`). When `false` (default), renders a clean native campaign briefing directly over the briefing backdrop. |
| `storyboard` | string | no | `""` | Optional relative path to a `.sty` storyboard file inside the pack (e.g. `"data/urban.sty"`). Loads districts, missions, briefings, and unlock hierarchy from the `.sty`; entries in `missions[]` then act as optional overrides (matched by `id` or `file`). |
| `starting_stats` | object | no | all `0` | Initial `strength`, `constitution`, `skill`, `stamina` (`0..255`). |
| `missions` | array | yes* | | Non-empty ordered list of missions (*optional when `"storyboard"` is set). |

### Mission-level fields

| Field | Type | Required | Default | Meaning |
|---|---|---|---|---|
| `id` | string or int | yes | | Unique mission ID within the pack. |
| `parent` | string, int, null, or array | no | `-1` | Unlock prerequisite. `-1`, `null`, `""`, or omitted means unlocked immediately. A single ID or array of IDs requires those mission(s) to be completed first. |
| `file` | string | yes | | Path to the `.ucm` file (resolved inside `mission/<pack_id>/` first, then vanilla game root). Keep the `levels/<name>.ucm` prefix so in-mission voice paths (`talk2/<name>.ucm<id>.wav`) resolve cleanly. |
| `title` | string | no | file stem | Mission name shown in the list and briefing header. |
| `category` | string | no | `""` | Optional short tag (for example `"Cut Mission"`, `"Demo"`). |
| `briefing` | string | no | `""` | Optional briefing text (`\n` or `@` for line breaks). If empty, the briefing screen shows full live `.ucm` metadata. |
| `briefing_voice` | string | no | `""` | Optional `.wav` played on the briefing screen. |
| `notes` | string | no | `""` | Optional author notes displayed with metadata. |
| `has_balrog` | bool | no | auto | Force Balrog animations (auto-detected from `.ucm` spawns if omitted). |
| `has_bane` | bool | no | auto | Force Bane animations (auto-detected from `.ucm` spawns if omitted). |
| `is_semtex` | bool | no | `false` | Sets the `is_semtex` flag (`skymiss2`-style levels). |
| `violence` | bool | no | `true` | Sets the `VIOLENCE` flag. |
| `music_mode` | string | no | `"default"` | `"default"`, `"fight"`, `"assault"`, `"drive"`, or `"finale"`. |

## Asset overlays, custom worlds, and texture clumps

While a pack mission is active (or on its briefing screen), relative file reads check `mission/<pack_id>/` before falling back to the base game folder. You can override `.ucm`, `.iam`, `.map`, `.lgt`, `text/*.txt`, `talk2/*.wav`, `server/prims/*.prm`, and `server/textures/world<N>/` (`tex###hi.tga`, `sky.tga`, `style.tma`, `textype.txt`, `soundfx.ini`) locally inside your pack without touching vanilla files.

Custom texture sets **`World22..World255`** exported by Darcis Shield Style Editor are supported automatically whenever `server/textures/world<N>/style.tma` exists inside the pack (or game folder). World and prim texture caches are invalidated when entering or exiting a pack so overrides never bleed back into the vanilla campaign.

If a level does not have a matching `clumps/<level>.txc` file, the engine automatically resolves missing texture pages from the retail `clumps/*.txc` archives (prioritizing clumps that share the same `.iam` map or `TEXTURE_set`, then `frontend.txc`, then the remaining clumps). Custom missions that reuse vanilla textures do not need to pack their own `.txc`.

## Save isolation

- **Campaign progress:** stored separately in `<USERDATA>/saves/missions/<pack_id>.json`. Deleting that file resets the pack cleanly.
- **In-mission quick saves:** stored in `<USERDATA>/saves/quicksave_m_<pack_id>_<mission_id>.sav`, completely separate from vanilla quick saves (`quicksave_<level>.sav`).
- **Vanilla campaign:** `saves/slot*.wag`, district progression, Darci/Roper stats, and civilian casualty warnings are snapshotted on launch and restored on return, so Extra Missions never leak into a vanilla playthrough.

## Optional pack localization

When a localization mod (for example `russian`) is active, the loader checks for `mission/<pack_id>/pack.<mod_name>.json` before falling back to `pack.json` and the active localization table.

## Command-line testing

You can jump straight into any pack mission without going through intro videos or menus (including locked missions during development):

```text
OpenChaos.exe --extra-mission <pack_id>:<mission_id> --windowed
OpenChaos.exe --pack <pack_id> --mission <mission_id> --windowed --width 1280 --height 720
```
