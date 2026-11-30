# Time, weather, and lobby notices

## Host pause and the environment cycle

- A Windows UCRT64 build regenerated the BOTW 1.9.0 main module with 213 resolved sites.
  Gamelib `3448e8bf486f78cb`, the app, and the multiplayer core, animation selector,
  WebRTC loopback, and direct relay checks passed. The 52 game-site and 59 layout checks passed.
- Two direct WebRTC peers on the Great Plateau used copied saves, an RTX 4050 Laptop GPU
  with driver 610.88, 960×540 at 50% render scale, a 1400 MiB VRAM budget, and Vulkan heap
  copy off. At 30 FPS, the host's clock stayed fixed in the inventory before admission and
  advanced one game minute per real second after the client joined. It kept that rate on
  the map and after resuming. The host clock and world update counter both stopped when the
  last client left with the map open. They stayed stopped with multiplayer disabled and
  advanced again when the host closed the map.
- A scratch fixture seeded the host's native clear and rain forecast slots and set both
  clocks just before noon. The game advanced through noon while the host's inventory
  stayed open and Link's position stayed fixed. Both weather jobs switched to rain. The
  client's clock followed and its HUD read all five updated host forecast entries.
- The run also passed with the host at 60 FPS and the client at 30 FPS on the same
  settings. The host's quick weapon selector kept the same clock rate. Opening the
  client's own inventory froze the client's clock.
- The fixture and logs are under ignored `build/m25-action-sync/`, in
  `check-pause-live.py`, `pause-live-{30,60}.log`, and `pause-weather-{30,60}/`.
- A 30 FPS rerun on the same setup toggled the host's sync preference with the
  inventory open and a client still connected. Turning sync off stopped both the
  host clock and World Manager update counter. Turning it back on restored one
  game minute per real second while the inventory stayed open. The client HUD
  returned to its native forecast and then followed the host again. The Windows
  rebuild and all four multiplayer checks passed. The focused replay is in
  `build/m25-action-sync/pause-optout-toggle.log` and `pause-optout-toggle-30/`.

## Native weather priority and host forecast

- The Windows build and the multiplayer core, animation selector, WebRTC, and direct relay
  checks passed. The relay check covered a mixed five-slot forecast and rejection of an out-of-range
  weather value. The 52 game-site checks and 59 layout checks passed. Regeneration resolved
  212 sites for BOTW 1.9.0 and produced gamelib `d0f3591d6dde55ca`.
- Two Windows peers used direct WebRTC, copied saves, and a 30 FPS cap on the RTX 4050 Laptop GPU
  (610.88). They ran at 960×540 with 50% render scale, a 1400 MiB VRAM budget, and Vulkan heap
  copy off. A client in Zora's Domain kept rain in its world and HUD while the Plateau host held
  clear. After moving to Kakariko, the client's native forecast was clear, cloudy, clear, clear,
  cloudy. Its HUD read the host's clear, clear, clear, clear, cloudy sequence. With the host clock
  held at 08:15, the client repainted for a host rain request and again for clear. The sky and
  precipitation followed the native blend. Toggling sync off restored the client's own icons.
  Both HUDs displayed the same sequence after the host clock resumed.
- A separate run with Vah Ruta's progression flags set kept the native clear weather request in
  Zora's Domain while the host requested rain. After moving to Kakariko, the client followed the
  host again. This check used a copied save and the game's progression flag test controls.
- Logs and captures are in `build/m25-action-sync/weather-hud-verified/` and
  `build/m25-action-sync/weather-ruta-cleared/`.

## M2.5 smoother environment sync

- The Windows UCRT64 app linked with gamelib `be47daf941612328`. The multiplayer core, animation
  selector, WebRTC loopback, and direct relay checks passed. A synthetic clock fixture used the
  actual sync routine with mock TimeMgr and WM_Time buffers. It checked equal correction after
  one simulated second at 30, 60, 90 and 120 FPS, the short path across midnight, the correction
  deadband, and the pre-paraglider fallback.
- Two local Windows peers played BOTW 1.9.0 on the Great Plateau. Both used an NVIDIA RTX 4050
  Laptop GPU with driver 610.88, 960×540 at 50% render scale, a 1400 MiB VRAM budget, and Vulkan
  heap copy off. The host ran at 30 FPS, and the client ran separate sessions at 30 and 60 FPS.
  A host clear-to-rain request brought the client's native cloud blend from 0 to about 0.26
  over six seconds at both rates. Switching to clear brought it back near zero over the next
  six seconds. The client's clock eased from the pre-paraglider 11:00 cap to a held host
  06:00 in both runs. The native cap still interrupted following a host later than 11:00.
- At 30 FPS on a scratch client with the progression gate cleared, the same clock followed
  23:54 to 00:06 forward across midnight and settled within one in-game minute.
- In that run, the host released its clear override into a rainy native forecast seeded by
  `SAVAGEWIND_TEST_WEATHER=2`. Eleven seconds into the transition, the host and client cloud
  blends were 0.503 and 0.501. The CSV traces and 60 FPS screenshots are under ignored
  `build/m25-action-sync/environment-smooth-30/` and `environment-smooth-60/`.

## M2.5 first slice

- Windows UCRT64 runtime objects and app link passed. The multiplayer core, WebRTC loopback, direct
  eight-peer relay, native-clock fixture, 52 game-site checks, and 59 layout checks passed. The UI-text
  check found no missing entries. Linux x86-64 cross-compilation passed for the changed runtime and UI sources.
- The mock lobby check covered the initial environment on late join, an outdated roster epoch, a client
  attempting to send environment state, host withdrawal, and one admission notice per join or rejoin.
- Regeneration resolved 189 sites for BOTW 1.9.0 and produced Windows x86-64-v3 gamelib
  `13365c313591b27e`. The current application source ID is `7e16c3fb15753cf38ba9ed5e7c543212bc4b4306`
  on Windows and Linux. The build reused 1,058 objects whose regenerated translation units were byte-identical.
- The two-game Windows WebRTC run with that library used the same GPU and display settings below.
  The client started about 13 in-game hours behind. It adopted the untouched host's clear weather,
  advanced with the host's clock, and showed rain after the control probe requested it on the host.
  Both rain captures display 06:05 PM and matching rain indicators. Client and host opt-out each returned
  control to the client's local clock and weather. Re-enabling synchronization converged again. The
  rejoin around midnight recovered immediately. The host captured one notice per admission above the
  game with F1 closed. The existing-client notification is covered by the mock lobby test.
  Scratch evidence is in `build/m25-live-wop3o6bw/`, including `host/build/frames/window_01170.png`.
- To repeat the two-game check, use the ignored `build/m25_build_probe.py` and
  `build/m25_run_probe.py`. The scratch executable reuses the production build and adds a local
  file-backed clipboard, setting toggles, and trace messages. The production app and local launch script
  are in `build/m25-build/`. Use scratch saves and settings for control commands.
- A two-game Windows shrine round trip kept both players in the lobby. The client followed the host
  while both were in the shrine. After a native elevator exit, the client and host kept different clock
  values. The client converged again after returning to the shrine. The probe is
  `build/m25_run_travel.py`. The final build's logs are in `build/m25-travel-bwm4nvpt/`.
- The initial two-game Windows run used BOTW 1.9.0 on the Plateau, a 30 FPS target and measured 30 FPS,
  960x540 at 50% render scale, 1400 MiB VRAM budget, and Vulkan heap copy off. The host used the NVIDIA
  RTX 4050 Laptop GPU (610.88) and the client used AMD Radeon Graphics (25.10.30.02). With the old
  gamelib the clocks converged from 18:00 vs 05:00, progressed together, and converged after a rejoin
  around midnight. Forced clear, rain, and cloudy followed the host. Client opt-out restored local
  control. The scratch logs are under ignored `build/m25-live-3p_nfe1g/`.
- The client keeps its native clock speed and progression gate. A client before the paraglider can still
  hit the native 11:00 cap between samples when the host is past it. Verify mixed progression before
  claiming full clock fidelity. Native Linux and mixed-platform environment checks remain open.
- Disconnect notices passed in two 30 FPS Windows games using gamelib `13365c313591b27e` and source ID
  `538ba47fbd6d1889fc1fff8728b9714a85a6cc8f`. Client Leave produced a named notice on the host and a
  local notice on the client. After rejoin, host Leave produced a local notice on the host and both
  notices on the client. The client Leave screenshots with F1 closed are under
  `build/m25-disconnect-unbcilnp/`, in each player's `build/frames/window_01365.png`.
  The mock lobby also checked the departed name on a surviving client after same-slot rejoin.
  The multiplayer, WebRTC, direct and UI-text checks passed, and the changed sources cross-compiled for Linux.
