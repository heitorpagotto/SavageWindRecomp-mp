# Rebase onto Savage Wind 0.7.0-beta.1

Status: rebase, interface and F1 page done and committed on `multiplayer/0.7.0-beta.1`. Windows build and
gameplay checks are open (see Next).

## Setup

- Upstream tag `v0.7.0-beta.1` (`9e6b1d6`) was fetched into the local repo without adding a remote.
- Work branch `multiplayer/0.7.0-beta.1` starts at that tag. The fork's whole diff came in with
  `git merge --squash 0.7.0-beta-update/swmmplus-test` (fork base `f488af7`, 53 commits). The old branch is
  untouched. Nothing is pushed.
- Planned commits on the work branch:
  1. Rebase: conflicts resolved, the build compiles, and the multiplayer tests pass.
  2. Runtime interface: `runtime/ext.h` replaces `#ifdef SW_MULTIPLAYER` blocks in upstream files.
  3. UI: Multiplayer becomes an F1 page. In 0.7.0 the game's System > Options opens the F1 menu, so the old
     page in the game's Options screen can't be reached (`SAVAGEWIND_GAME_OPTIONS_SCREEN=1` restores that screen).

## Conflict resolutions so far

- `tools/game_sites.py`, `runtime/game_sites.h`, i18n tables: both sides kept. `horse_cam_lr` appears once, and
  `X(mp_warp_effect_fade)` ends the X-list.
- `.github/workflows/windows.yml`: upstream's step order with the fork's `MP_RTC_PREFIX` build.
- `Makefile`: `RUNTIME_CONFIG` keeps upstream's macOS renderer term and adds the multiplayer term. The
  dist recipe calls `stage-ui-fonts`, which now also stages FontAwesome. Both sides' test targets are kept.
- `runtime/ui/quick_hint_font.{h,mm}`: upstream's files. The fork's `game_bitmap_fonts_load` is dropped.
  `game_fonts_add` no longer clears pending cells, so multiplayer can add the NormalS_00 name font next to
  achievements before `game_fonts_fill`.
- `runtime/services/test_warp.c`: upstream re-resolves the game-data manager on every call and has no shared
  cache, so the fork's per-thread `TimeDataSite` cache was dropped. `world_time_read` and `world_time_sync`
  are kept and call `time_flags(now, flags)`.

- `runtime/services/fs.c`: upstream's multi-layer mod overlay. The fork's double `free(nf)` merge artifact was
  removed. The fork's `ov_extended_meta` leak fix and `game_place_reset()` were kept. The remote Link file builder
  moved to `runtime/multiplayer_romfs.c` behind `RtRomfsBuild`. Two upstream changes broke the old code: the
  `overlay_file()` helper is gone (now `mods_find_file`), and `fs_game_file()` returns NULL while the image is
  indexed (`game_image_open` is set afterwards). The provider reads through `image_file(R, ...)` instead.
- `runtime/weather.c`: upstream's file, plus `rt_ext_weather_owned()`. The host-weather hooks (`rt_mp_weather_*`,
  `world_weather_read/forecast`) moved to `runtime/multiplayer_weather.c`.
- `runtime/nvn/vulkan/exec.c`: the camera gate is `rt_ext_overlay_camera()`. `vk_world_view_projection` follows
  upstream's `fg_ysign`. The per-present candidate reset was kept because upstream clears candidates only in
  `vk_fg_generate`.
- `runtime/nvn/vulkan/device.c`: upstream's frame-generation loop. It now takes the camera before frame
  generation, calls `menu_overlay_set(&os, camera)` and `rt_ext_window_tick`/`rt_ext_shutdown`, and leaves
  `menu_render`'s signature as upstream has it.
- `runtime/settings.{c,h}`, `runtime/main.c`: upstream's files plus `rt_ext_setting_load`/`rt_ext_settings_save`
  and `rt_ext_boot`. The multiplayer settings live in `runtime/multiplayer.c`, which ends with the
  `RT_EXTENSION(g_multiplayer_ext)` registration.

## Runtime interface (runtime/ext.h, runtime/ext.c)

`RtExt` callbacks: boot, window_tick, shutdown, setting_load/settings_save, romfs_build, overlay_camera/active/draw,
fonts_wanted/add, page_name/icon/draw, weather_owned. Registration uses a constructor (`RT_EXTENSION`).
`multiplayer_page_draw`, `multiplayer_overlay_draw` and `multiplayer_fonts_add` are declared in
`runtime/multiplayer.h` and must be implemented in `runtime/ui/multiplayer.mm` (still TODO).
Getters were renamed from `fs_multiplayer_*` to `swmp_romfs_*`.

## Other fixes made during the rebase

- `Makefile`: the merge left one `endif` for two blocks (upstream's `test-quick-replace` and the fork's WebRTC
  tests), so make stopped at parse time. Each block has its own `endif` again. Multiplayer compile flags now
  apply only to multiplayer files (`MP_MODULE_OBJ`, `ui/multiplayer.o`, `multiplayer.o`).
- i18n: two stale 0.6 entries that the merge brought back were removed. The tables are upstream's plus 31
  multiplayer entries.
- `runtime/multiplayer.c`'s `#else` branch also stubs `rt_mp_weather_*` for builds without multiplayer (macOS),
  as the fork's `weather.c` did.
- The F1 page stores the player name as `multiplayer_name` in savagewind.ini (it was a static buffer).
- `runtime/ui/multiplayer.h` was removed. The page, overlay and font functions are declared in
  `runtime/multiplayer.h`.

## Verification (2026-11-30, Linux host, no game run)

- `podman run ... localhost/savagewind-multiplayer-build:amd64 make B=build/mp070-check
  DEPS=build/linux/x86_64/deps ARCH=x86_64 build/mp070-check/savagewind`: builds and links with no errors and no
  warnings in the changed files.
- Passed: `test-multiplayer`, `test-multiplayer-animations`, `test-multiplayer-webrtc` and
  `test-multiplayer-direct` (in the same container, `CC=clang MP_RTC_PREFIX=build/linux/x86_64/deps`),
  `tools/test_game_sites.py` (55 checks), `tools/test_layout.py` (59 checks), and `tools/i18n_check.py`
  (0 missing, 0 unused).
- Not run: the Windows build, `make gen` and the gamelib against 0.7.0's `-O2` generator, and gameplay.

## Follow-up (2026-11-30): review fixes and a Linux smoke run

Fixes in the working tree (not committed):
- `runtime/ui/menu.mm`: `menu_render` returned early unless the F1 menu had something of its own to draw, so the
  multiplayer overlay (names, markers, notices) would never show by itself. It now also draws while
  `g_overlay_on`.
- `runtime/ui/multiplayer.mm`: the name font is used only while it's still in the current atlas.
- `runtime/ui/menu.mm`: the sidebar has room for module pages next to the developer pages (`n < 7`).

Linux single-instance run (RTX 3070 Ti, 60 FPS cap, BOTW 1.9.0 + DLC 3.0, no peer):
- The game code came from the player's own exefs, inside the container, into `build/mp070-check/generated`
  (337 sites). `swgame.so` ID `7b67c3adb62784f9` matches the app.
- Scratch data root `build/mp070-run`: game folders symlinked, a copy of the whole `save/save_0` (slot 0
  alone leaves the title without Continue), and its own savagewind.ini. Screenshots go to
  `<data root>/build/frames`.
- Log: `remote Link interaction resources ready`, 194 equipment aliases, 305 item aliases, 632 new RomFS
  files, `game fonts for the overlay`. With `SAVAGEWIND_INPUT=1200:A:8,1500:A:8,1800:A:8` and
  `SAVAGEWIND_TEST_WARP=plateau`, Link loaded into MainField/D-6 (about 588k draws per log line). It ran for
  about 60 s in the world with no errors and no crash.
- The player's session has `SAVAGEWIND_ROMFS_OVERLAY=~/.local/share/SWMM/overlay` (left by old SWMM's loader:
  5 files in Pack, System, aoc). Every run had that layer, and the remote Link files were still made.
- Not seen: `start_at_continue = 1` stayed on the title with Continue selected. The F1 page didn't show up in
  the frame screenshots, which seem to capture only the game picture. Check the page in a visible window.

## Next

1. Windows: `bash build.sh windows --game <extracted>` (regenerates the game code: 0.7.0 builds it with `-O2`
   and the core-yield change). Check the startup log's `[gamelib]` ID.
2. Two peers on 1.9.0 at 30 and 60 FPS:
   - F1 > Multiplayer: enable, host, invite and reply, start, and leave.
   - Overhead names, map and minimap markers, and join and leave notices.
   - Remote Link assets: look for `[multiplayer] prepared N equipment aliases` in the log.
   - Host weather and forecast, and a mod layer from SWMM+ or `mods/` together with multiplayer.
3. Check the remote Link with a content mod that changes `Actor/ActorInfo.product.sbyml` or Link's packs. The
   builder steps aside when a mod layer has those paths (`fs->modded`), which leaves NPC placeholders.
4. Linux gameplay (M7), then refresh the AppImage with `bash build.sh linux`.
