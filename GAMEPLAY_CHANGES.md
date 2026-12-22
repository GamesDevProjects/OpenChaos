# Gameplay Changes — OpenChaos vs Original

How OpenChaos differs from the **retail PC version** of Urban Chaos in terms of gameplay.
This covers changes to gameplay, controls, cheats, and mechanics — anything that affects how the game plays.
Pure graphics/rendering changes (renderer, effects) are not listed here.

---

## General

- Game speed is slightly slower than the retail version. The in-game timer now matches real-world time: 5 minutes on the in-game timer equals 5 real minutes.

- Camera — rotating the camera is now a mandatory control element (mouse or stick). The camera can now be rotated freely and won't go inside walls and other objects.

- Pedestrian variety: recycled pedestrians pick one of three looks (two street models, or the varied civilian model with one of its four bodies) instead of always the plain body. The original variation was commented out because it combined bodies with models they were not made for.

- The gamepad cheats are carried over from the PS1 version, but the button combinations used to trigger them have been changed, and one new cheat was added. These cheats are also available on keyboard through the F9 console.

- The old `.ini` config file is now ignored, except for the one setting that selects the localization language — everything else in it is no longer read. OpenChaos keeps its own settings in a separate file in your user folder (on Windows: `%APPDATA%\OpenChaos\OpenChaos.config.json`). A unified 5-tab in-game **Settings** menu (accessible from both the Main Menu and Pause Menu) exposes video, display mode, resolution, FOV, ultrawide, graphics details, control scheme, KBM key rebinding, sensitivity/deadzones, audio volumes, language mods, and an **About** screen.

- Save games are no longer stored in the `saves` folder inside the game directory — they are now written to your user folder (on Windows: `%APPDATA%\OpenChaos\saves`). When loading, the game reads saves from both your user folder and the game's own folder.

- In-mission quick save and load (`ext_in_mission_saves`, enabled in fork builds; see [FEATURE_FLAGS.md](FEATURE_FLAGS.md)): the pause menu has "Save game" and "Load game", and the mission-failed screen offers "Load game" when the save matches your current campaign progress. There is one quick save per level, kept in the same user folder as the campaign saves; saving on one level never overwrites another level's save, and a save stays until you overwrite it. Saving works on foot, outside a fight and outside cutscenes. No keyboard or gamepad shortcut is bound, and the save/load messages can be translated by localization mods. A load does not restore sound and music, purely visual effects, or the random-number stream. It does restore the campaign progress stored with the save; if that differs from your current progress, loading from the pause menu asks for confirmation first.

- In-game **Achievements** (`ext_achievements`, enabled in fork builds): 41 curated achievements covering non-obvious gameplay mechanics (including sitting on benches and flying kicks) and campaign secrets, accessible from both the Main Menu and the Pause Menu.

## Controls

- **Modern Keyboard + Mouse (default, rebindable):** Moving the mouse rotates the camera freely around your character, and mouse buttons are used alongside WASD movement. All 24 Modern KBM actions (18 On-Foot + 6 independent In-Vehicle controls, including decoupled vehicle steering) can be rebound live in **Settings → Controls → Key Bindings** across keyboard keys (including the ISO `<>|` key) and mouse buttons (including **Mouse 4 / Mouse 5**), with context-scoped conflict swapping and `Reset to Defaults`. See [docs/topics/controls_and_keybinds.md](docs/topics/controls_and_keybinds.md).

- **Classic 1999 Controls (`Settings → Controls → Control Scheme: Classic`):** Restores the authentic 1999 PC keyboard-only tank control scheme with 16 rebindable keyboard keys (all 13 original actions plus `F5`/`F6`/`F7` camera presets): tank movement, auto-follow camera, mouse capture suppression, unified `Action` (`C` for interact, hold-running sprint, and hold-still crouch), 1st-person arrow look (`A`), body-cone melee targeting, `Enter` inventory cycle, digital car steering, and the original combined brake-to-reverse pedal.

- **Gamepad support (seamless hot-switch):** Xbox-compatible controllers and DualSense work over USB and Bluetooth with rumble (plus LED lighting and adaptive triggers on DualSense). Gamepad bindings remain fixed (displayed read-only via Xbox/PlayStation icons in **Key Bindings**) and always use OpenChaos's modern analog controls — touching a gamepad automatically hot-switches out of Classic 1999 KBM mode.

- **Controls reference:** The legacy Pause Menu `Help` screen was removed in favor of **Settings → Controls → Key Bindings**, which lists every action's binding, read-only Xbox/PlayStation icon, and a footer hint explaining its roles.

## On foot

- Rolls — you can now roll in any direction, including while running.

- Added a slow-walk mode, as on the PS1 version.

- Sprint, crawl (stealth mode) and the action button are now three separate buttons instead of one.

## Melee combat

- Melee target switching — targets now switch automatically: press attack while aiming the camera toward a new enemy and you'll retarget them. The target-switch button (the action button) now picks enemies primarily by the direction the camera is facing.

- Kicking a downed enemy is now slightly easier (the kick has a bit more range).

## Weapons & shooting

- The M16's automatic fire rate may have changed slightly.

- Starting to run no longer interrupts your M16 fire.

- The aiming dotted lines (shown when an enemy is aiming at you) have been removed. The target marker itself stays.

## Vehicles

- Cars — spinning out is harder to trigger (it takes more to lose control and spin out), and steering, acceleration and braking may behave a little differently. In **Modern** mode (and on gamepad), steering/pedals are decoupled from on-foot KBM bindings and braking uses a separate reverse button so braking does not automatically put the car into reverse. In **Classic 1999** KBM mode, digital steering and the original 1999 combined brake-to-reverse pedal are restored. You can also get out of the car while it's still moving, as long as it has almost stopped.

- You can now climb onto the ordinary police car (the non-SUV one).
