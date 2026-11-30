# Repository and upstream context

## Branch and baseline

- Working branch `multiplayer/0.7.0-beta.1`, based on upstream tag `v0.7.0-beta.1` (`9e6b1d6`). The earlier
  branches (`multiplayer/windows-test`, `0.7.0-beta-update/swmmplus-test`) were based on `f488af7`.
  [Rebase notes](handoff/rebase-0.7.0.md)
- Historical upstream baseline `f488af7`. The bootstrap is `2b9a27c` and the synthetic lobby is `11ed467`.
- Fork remote is `origin`. Identify the current upstream release and inspect the branch before updating it.

## Manual release updates

The project owner selects and brings in new Savage Wind releases. Record the chosen upstream tag or commit.
Preserve local edits, game data, settings, and saves. Review conflicts around the Makefile, settings, UI,
runtime lifecycle, and guest sites, then rebuild and verify both platforms. Follow upstream's `test` branch
conventions when preparing an upstream contribution. [Contribution guide](../CONTRIBUTING.md)

## Savage Wind architecture relevant to multiplayer

- `tools/`: NSO loading, layout, lifting, code generation, version-aware game sites, and instruction patches.
- `runtime/`: host OS replacement, HLE, platform code, settings, save handling, input, and UI.
- `runtime/nvn/`: graphics and Vulkan backend. Multiplayer currently needs no Vulkan change.
- `runtime/ext.h`, `runtime/ext.c`: the runtime's extension points. Upstream files call `rt_ext_*` and know
  nothing of multiplayer: lifecycle, settings keys, RomFS files, the overlay and its camera and fonts, an F1 page,
  and weather ownership. `runtime/multiplayer.c` registers multiplayer with `RT_EXTENSION`. Add a callback here
  rather than a `#ifdef SW_MULTIPLAYER` block in an upstream file.
- `runtime/ui/game_options.mm`: the game's own Options screen. Since 0.7.0 its Options button opens the F1 menu,
  so multiplayer has no page there.
- `tools/game_sites.py`: version-aware discovery of guest addresses. New actor, damage, flag, chest, and event hooks
  belong here.
- `tools/patches.py`: generated hooks. Every replaced instruction must be asserted.
- `runtime/game_sites.h`: names runtime-visible guest addresses. Runtime code must use `g_site`, not hard-coded
  addresses.
- `runtime/gamelib.c` and `runtime/gamelib.h`: load the locally generated game library and its site table.
- `runtime/hle.h`: `RT_ON_RESET` registration. Every per-boot multiplayer guest pointer, actor handle, or guest-side
  cache must be discarded through reset handling.
- `runtime/main.c`: boot/reboot lifecycle. The app can tear down the guest and boot again inside one process.
- `runtime/ui/menu.mm`: the F1 menu. It lists extension pages after the developer pages (ids from 100), draws
  the extension overlay before `ImGui::Render`, and adds extension fonts before `game_fonts_fill`.
- `runtime/settings.c` and `runtime/settings.h`: persisted options. Player-facing changes require translation updates.
- `runtime/ui/i18n/`: translation tables. Run `python3 tools/i18n_check.py` after adding UI text.
- `runtime/multiplayer.c`: window-thread ownership, the multiplayer settings, and the `RtExt` registration.
  The window thread publishes the admitted roster for the guest update.
- `runtime/ui/multiplayer.mm`: the F1 Multiplayer page (option rows), the overhead names, map and minimap
  markers, join and leave notices, and the NormalS_00 name font.
- `runtime/multiplayer_romfs.c`: the remote Link's generated RomFS files, through `RtRomfsBuild`.
- `runtime/multiplayer_weather.c`: the host weather and forecast hooks (`rt_mp_weather_*`).
- `runtime/multiplayer_presence.c`: the 1.9.0 guest menu update hook owns native creation, indexed deletion,
  and per-boot placeholder state.
- `Makefile` adds the native multiplayer objects to Windows and Linux builds. The standalone networking and
  session tests run independently of the game. `tools/build_multiplayer_deps.sh` builds the pinned RTC dependency.

## Required implementation conventions

- Follow nearby indentation, naming, and error handling. C style reference: `settings_load` in `runtime/settings.c`.
- Add strict optional site groups: if every signature required for a feature is not found, leave that feature off.
- Do not retain guest pointers across reboot.
- Keep network I/O off the game thread, but only read/write guest state on the game thread.
- Multiplayer simulation uses its own fixed tick. Do not use presented-frame or generated-frame time by accident.
- Test 30/60/90/120 FPS when gameplay integration begins.
- Preserve guest FP/SIMD semantics and calling conventions.

## Current multiplayer files

- `mods/multiplayer/protocol.[ch]`: packet and player-snapshot codecs.
- `mods/multiplayer/session.[ch]`: host/client and peer bookkeeping.
- `mods/multiplayer/transport.h`: connection-scoped event and send interface.
- `mods/multiplayer/lobby_protocol.h`, `lobby.[ch]`: lobby payloads and control dispatch.
- `mods/multiplayer/mock_transport.[ch]`: bounded in-process transport with state faults.
- `mods/multiplayer/demo.c`: eight-player mock lobby and snapshot demonstration.
- `mods/multiplayer/webrtc.[ch]` provides bounded WebRTC channels and link ownership via libdatachannel.
- `mods/multiplayer/direct.[ch]` implements the native invite and reply exchange. The HTTPS service is a standalone test fixture.
- `tests/test_multiplayer.c`, `tests/test_multiplayer_webrtc.c`, and `tests/test_multiplayer_rendezvous.c`
  cover the synthetic core, encrypted lobby, and prototype HTTPS signaling. `tests/test_multiplayer_direct.c` covers the native exchange.
- The Makefile exposes `test-multiplayer`, `multiplayer-demo`, `test-multiplayer-webrtc`, and
  `test-multiplayer-direct` and `test-multiplayer-rendezvous`.

## Bootstrap build environment (historical)

- GCC: 16.2.1.
- Clang: absent in this environment, although Clang remains the project's normal compiler.
- ASan/UBSan runtime libraries were absent, so sanitizer linking could not run.
- GCC `-fanalyzer` was used successfully on the protocol, session, and demo sources.
- No generated game sources or extracted game files were needed for current tests.
