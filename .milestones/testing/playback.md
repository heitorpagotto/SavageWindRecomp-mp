# Movement and animation playback


## Chest openings

- Setup (2026-12-01): as the Cryonis runs (gamelib `a1809497cc783673`, 30 FPS cap, `save_full`, no
  boots). The host walked to the Shrine of Resurrection chests and pressed A. Runs
  `build/m28-bombs/chest1` and `chest2`.
- Checked: from the front of the chest at (-1113.0, 237.3, 1890.6), the host traced
  `GetTreasurebox_Unlock`, clip `Demo_Get_Unlock_Treasurebox` (44 frames), action `ChestOpen`. From
  behind the chest at (-1111.8, 237.4, 1894.3) it traced `GetTreasurebox_Kick_Damage`,
  `Demo_Get_Kick_Treasurebox_Damage` (65), `ChestKickHurt`. The client logged
  `remote animation ChestOpen` and `ChestKickHurt` about 0.2 s later.
  `test-multiplayer-animations` covers the state mappings and the crouched variants.
- Not checked: the poses by eye (the shrine is dark, and the client's own Link stood in front of the
  host in both runs), the Slate and crouched variants, `ChestKick` with boots, and Windows.
- Follow-up (2026-12-02), Plateau chests in daylight and Dungeon000 (`chest3`…`chest14`):
  - Dungeon000 chests open with `GetTreasurebox_Unlock_Conductor`, and the client played
    `ChestOpenSlate`. The chest-open event (`Demo000_0`) picks it by stage and chest.
  - Barefoot: front `ChestOpen`, side and back `ChestKickHurt`. With Hylian trousers (`save_hylian`):
    back and side `ChestKick`.
  - Crouched: `Demo_Get_Unlock_Treasurebox_Squat_FootL` → `ChestOpenCrouchLeft` (`chest5`), and
    `Demo_Get_Punch_Treasurebox_Damage_Squat_FootL` → `ChestPunchHurtCrouchLeft` (`chest14`). In
    `chest5` the client went from the crouched clip to the standing `ChestOpen` once the clip ended
    (fixed). In `chest14` the client kept the crouched punch until `CrouchIdle` 11 s later.
  - Poses (`play1`): `fx play` on the client forced each state on a settled proxy at the spawn. The
    crops show the lid lift, the kick, the sitting foot grab, the crouched reach and the cast.
  - `chest8`: the remote Link was in a T-pose through a real `ChestOpen`. Its proxy had been created
    about 4 s before, after the client teleported, with the Slate tutorial on the client's screen.
    Not reproduced on a settled proxy.
  - The views from the client were mostly blocked: by its own Link, by walls in Dungeon000, and by
    the Slate tutorial popup.
- Follow-up fixes (2026-12-02, same setup):
  - T-pose (`tpose1`, before the fix): the client opened Plateau chest 2 and its `Demo318_0` Slate
    tutorial started. The host teleported 2 m away. The client created the proxy during the event
    (`proxy shown: event 1 'Demo318_0'`), its frame stayed at 0, and screenshots show a T-pose. With
    the fix (`tpose2`) the proxy was created once the event ended (`event 0`), animated, and showed
    posed beside the chest. During the following `Demo000_0` it held frame 12, not a T-pose.
  - Crouched variants in play (`hfootr`, a 14-frame crouch-walk): `ChestOpenSlateCrouchLeft`
    (`crouch1`), `ChestOpenSlateCrouchRight` (`crouch7`), `ChestOpenCrouchRight` (`crouch4`, `crouch6`,
    `crouch10`), and `ChestPunchHurtCrouchRight` (chest 2 from the east side, `crouch11`, `crouch12`).
    The client held each until `CrouchIdle`. Poses not seen: the client's camera never framed the
    host (its own Link, walls, a rock), and `fx play` (`play2`, `play3`) is overridden by the idle sync.
  - Crouched turn: in `crouch11` the client played `Idle` for 0.16 s (host `DemoTurn`, clip
    `Squat_Wait_FootR`) before the crouched punch. With the fix (`crouch12`) it went `CrouchIdle`,
    `ChestPunchHurtCrouchRight`, `CrouchIdle`.

## Guard hops, glide leans, held bow, rune casts, and the swing trail length

- Setup (2026-12-01): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `1c66827b18bd503a`
  (no site change), 30 FPS cap, two local peers at 50% render scale. Save `build/m28-bombs/save_full`
  (Traveler's Sword, Traveler's Shield and Traveler's Bow equipped, 30 arrows, paraglider, Slate and runes) with
  `FLAGS` adding `IsGet_PlayerStole2`, `IsGet_Obj_DRStone_A_01`, the rune flags and
  `PlayerEquipItemType=3`.
- Harness (ignored, local): `build/m28-bombs/anim_duo.py` takes steps `face`, `h:<cmd>,<args>`,
  `c:<cmd>,<args>`, `s:<seconds>`, `shot:<tag>,<n>,<gap>`, `hburst:<tag>,<n>,<gap>`, `up:<dy>`.
  `DIST`, `YAWOFF`, `PITCH`. `fx rune <n>` writes the selected rune. `SWMP_FIXTURE_BONES=1` logs the
  bone nearest each equipped item on base-state changes, `SWMP_FIXTURE_PHYSICS=1` brings back the
  armor physics dump (it crashed the client with default armor). Glide: `h:fly,on h:hold,x s:3
  h:release,x h:fly,off h:press,x,4` (goto snaps to the ground, and a higher flight leaves the 60 m
  retain radius).
- Checked:
  - `test-multiplayer` (trail length round trip, length without the trail rejected),
    `test-multiplayer-animations` (guard hop, glide and cast mappings), `-direct`, `-webrtc`,
    `git diff --check`.
  - Guard hops: the receiver played `GuardStepLeft`/`Right`, `GuardStepLand*` and `GuardBackJump*`.
    Screenshots show the shield raised in front and the sword out to the side through the hop.
  - Bow: the receiver played `BowHeld`, `BowWalk` and, while the host ran, `BowRun`. Tall grass hid the
    arms in every screenshot, so the new pose is not visually confirmed.
  - Glide: the host sent `GlideLeft/Right/Forward/Back` from `Float_Float_L/R/F/B`, and the receiver
    played `GlideForward`, `GlideBack` and `GlideRight`.
  - Rune: the host's cast clip was `Item_IceMaker_Start_R_HandL` and the receiver played
    `RuneCastRight` at phase 0.19.
  - Trail: the sender sent lengths 9 and 10 (0.0045, 0.005). The receiver's event then held the length.
- Not checked:
  - The trail on screen. Even the host's own native trail showed in only one of 20 burst frames at
    this resolution, so screenshots did not settle it either way.
  - The Slate on the receiver: in this harness the native `Item_Conductor` actor stays about 25 m from
    Link, so `rune_pose` is rejected and no Slate alias appears. The cast fix is from the clip and
    phase only.
  - Windows, other frame-rate caps, the other weapon families' hop layers, and a bow without arrows.

## Held weapon on the hand, slope slides, and armor cloth coverage

- Setup (2026-12-01): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, driver 620.73.04, gamelib
  `1c66827b18bd503a`, two local peers through `build/m28-bombs/gear_duo.py`.
- Floating weapon (30 FPS cap, `save_gear`, Windcleaver):
  - The sender's weapon matched `Weapon_R` exactly through every S1/SF frame (gap 0.0000 in 1006
    samples), so the sender's `weapon_in_hand` was not the cause.
  - On the receiver, the alias was 0.1–1.9 m from the proxy's hand during S1/SF (`[rhand]`). In the
    skinning hook, the weapon's bone 0 equalled the previous tick's placement and the proxy's hand
    equalled this tick's.
  - After the fix, the hook corrected every weapon palette (250 of 250, none skipped). The proxy's
    palette always came first. Screenshots (`ghand6` with the fix, `ghand7` without, same framing):
    without the fix the sword hung away from the hands in the SF frame, with it the sword stayed in the
    hands in all 15 frames.
- Final build (`ghf_*`, 30 FPS cap, `[handfix]` counter in the patched fixture copy only): Windcleaver,
  Traveler's Sword and Traveler's Spear swings and combos each had 400 of 400 weapon palettes corrected,
  none skipped. The largest moves were 1.84, 1.85 and 1.60 m. The spear and sword stayed in hand in
  the screenshots.
- Three peers (`gtrio1`, `gear_trio.py`, 30 FPS cap): Windcleaver host, spear client, sword third.
  Each peer logged both remote Links, their weapons and all three armor pieces as ready. Palettes
  corrected: host 300, client 400, third 600 (two armed remotes), none skipped. No crash or fatal line.
- Slide (30 FPS cap, Kakariko bank at 1831.3, 222, 1001.8):
  - Forward: the sender traced `Slide|Slide_F_0` → `SlideForward` and `SlideLand|Slide_Land_F` →
    `SlideLandForward`. The receiver played Fall, Land, `SlideForward`, `SlideLandForward`, Idle.
  - Backward (`gslide5`, host turned uphill before the drop): `Slide_B_50`/`Slide_B_0` →
    `SlideBack`, then `Slide_Land_B_50` → `SlideLandBack`. The receiver played both, and a screenshot
    shows the backward skid.
  - Brake did not occur. With the stick held during the slide, Link walked off the shallow bank.
- Cloth (60 FPS cap, host on CPUs 0–7, client on 8–15, eight host circles, the last 40 s of the
  client's `[vk]` lines):

  | Run | Save | Cloth | Remote present | Mean FPS | Mean max frame |
  | --- | --- | --- | --- | --- | --- |
  | `gpin_on1` | Hylian | on | yes | 18.9 | 170 ms |
  | `gpin_off1` | Hylian | off | yes | 19.9 | 165 ms |
  | `gpin_on3` | Hylian | on | yes | 20.4 | 169 ms |
  | `gset14` | set 014 | on | yes | 19.3 | 168 ms |
  | `gpin_off3` | Hylian | off | intermittent | 47.2 | 66 ms |

  `gpin_off3` held 60 FPS (17–18 ms) while the remote was removed and dropped to 8–11 FPS (160–200 ms)
  while it was present. The `gpin_*2` runs never connected and are excluded. Physics objects on the
  receiver: Hylian head and upper, set 014 head, upper and lower (the native lower has physics too), and
  the default hair (`save_bare`).
- Unit and build: `test-multiplayer`, `test-multiplayer-animations` (eight slide cases),
  `test-multiplayer-direct`, `test-multiplayer-webrtc`, `test_game_sites.py`, `test_layout.py`,
  `git diff --check`.
- Not checked: Windows, 90/120 FPS, the brake clips in play, and the stall source.

## Slope gaits, large-sword charge styles, swing trails, and armor cloth

- Setup (2026-12-01): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, driver 620.73.04, gamelib
  `1c66827b18bd503a` (no site change), 30 FPS cap, two local peers at 50% render scale. Saves were
  built by `build/m28-bombs/tools/mksave_gear.py`: `save_gear` (Windcleaver, Traveler's Sword,
  Twilight set) and `save_sword` (Traveler's Sword equipped, Hylian set).
- Harness (ignored, local) in `build/m28-bombs/`:
  - `gear_duo.py`: steps `side`, `swing`, `charge`, `combo`, `dense`, `circle`, `walk`/`run dx dz s`,
    `goto kind,name`. Use `OBS=x,z` to place the observer.
  - `SWMP_FIXTURE_TRACE=1` on the sender logs base, lower and upper state, clip, length, trail flag
    and action on change.
  - `SWMP_FIXTURE_REMOTE=1` on the receiver logs the remote animation, the weapon effect handle, and
    the armor and proxy physics pointers.
  - `grade.py` turns a trace into grades. `gdbblur.py` breaks on the ELink emit (`f_700159f00c`).
- Checked:
  - Unit: `test-multiplayer` (trail bit round trip, byte 7 valid, 8 rejected) and
    `test-multiplayer-animations` (slope mapping, carry on slopes, Windcleaver `CutChargeWait`, clip
    variants). `test-multiplayer-direct`, `test-multiplayer-webrtc`, `test_game_sites.py`,
    `test_layout.py`, `git diff --check`. A scratch program (`build/m28-bombs/pc/`) built the proxy and
    armor packs from the game's files and confirmed the in-place animation still builds.
  - Windcleaver: the sender traced `KatanaChargeStart` (40) → `KatanaChargeReady` (48) →
    `KatanaCharge` (48), then `StaminaOut`. Before this change the same input sampled Idle. The
    client showed the katana windup and crouched hold.
  - Trail: gdb showed `Blur_Default` emitted at each swing and the charge release, with the handle at
    `GameROMPlayer+0x780`. The flag was set for about 0.25 s per swing (S1, SF, sword S1–S3). On the
    client the event was created on the alias (it was 0 before the `ActorInfo` elink fix). Dense
    screenshots with the Traveler's Sword show a dark swing smear like the host's own.
  - Slopes at Kakariko Village: the sender selected `WalkUp` (34–48°), `RunUp`, `RunDown` (−24°) and
    `DashUp`. The receiver played the same actions with phase. The observer kept landing in water, so
    there is no clean screenshot of a slope gait.
  - Cloth: physics pointers on the client were 0 for all three armor aliases with the cloth files
    alone, and non-zero for head and upper with the active profile, matching the host's native
    armor. While the host ran a circle, the Cap of Twilight's tail streamed behind the remote Link.
  - No crash or fatal line in any run.
- Seen, not fixed: during Windcleaver S1/SF swings the remote weapon sometimes floats away from
  Link's hands. Native `Slide` (skidding down a too-steep slope) maps to Idle.
- Not checked: Windows, 60/90/120 FPS, the fan style (Korok Leaf), the spin `AxeChargeTired` in
  play, three peers, armor cloth on other sets, frame-time cost of the cloth.

## Battle stance, layered upper-body states, held weapon, and bow torso

- Setup (2026-11-30): Windows, BOTW 1.9.0 from the player's own files, gamelib `7fabf547b7759883`
  (`bash build.sh windows --game ...`), RTX 4050 Laptop GPU, NVIDIA 610.88, 30 FPS cap. Host
  960×540 at 50% render scale, observer 1600×900 at 100%.
- Native probes (single instance, control socket and memory reads):
  - The post-attack sequence ran `CutS3` → `WaitAttention`/`Nml_LockonBattle_Wait` for about 2 s →
    `Wait`/`Nml_LockonBattleToWait` → `Nml_Wait`.
  - The crouched whistle was `SquatWait`/`Squat_Wait_FootL` with `HorseCall` in the upper slot.
  - The scope was `WaitAttention` + `ItemScopeReady` (`Nml_Lockon_Wait`), and moving with it was
    `MoveAttention` (`Nml_Lockon_Run_F`).
  - A drawn weapon's matrix equalled `Weapon_R` exactly across 50+ samples.
  - Pressing L in that save did not raise a rune, so the rune states come from earlier records.
- Archive check: `Horse_Call_Squat`, `Item_IceMaker_Ready` and `Item_Scope_Ready` animate the upper
  bones with standing legs and waist. The plain `Sword_*`, `Sword_Blunt_*`, `Lsword_*` and
  `Spear_Attack_*` clips have no Root curves; only the `_Advance` ones do.
- Passed: `test-multiplayer` (weapon-state byte round trip and range), `test-multiplayer-animations`
  (whistle, rune, Magnesis, scope and battle mappings), `test-multiplayer-direct`,
  `test-multiplayer-webrtc`, and the Windows app build.
- Two peers through a local fixture (`build/m26-animation/`: `mp_fixture` control command and a
  file clipboard patched into copies of `control_game.c` and `multiplayer.c`):
  - The remote Link spawns with the shared state files. Before the dedupe it did not spawn.
  - Observed from the front: the branch stayed on the remote hand while drawn and mid-swing, and the
    crouched battle stance played after the combo.
  - Tall grass hid the hands during the stance.
  - The Ja Baij spot put a Guardian between camera and host, and Oman Au started a voice event that
    blocked attacks. The warp spot works with a camera pitch of -20 to -28°.
- Follow-up (same setup, observer framed through `frame()`):
  - The test save is early in the game: no achievements, no bow equipped (ZR plays `WeaponEquipNG`
    with `Equip_EmptyBow_On_Natural`) and no runes (L does nothing). `give` adds items (`[items]
    NormalArrow: value 30`), but D-pad Right opens the weapon ring, so the given bow was not equipped.
  - Rune, Magnesis and bow aim used the fixture's sender override (`mp_fixture force <idle> <walk>
    [pitch°]`, test build only). The crouched whistle, walking whistle and scope used real inputs.
  - The first masks failed. `Spine` (absent from ASSetting) and `SpineHalf` (no arms) left the scope,
    rune walk and Magnesis walk with hanging arms. Forced walking aim and the real walking whistle
    showed the same on the older layers.
  - With `Upper`, `ArmLR_SpineHalf` and `ArmLR`:
    - The remote Link stayed crouched with a hand at the mouth while whistling.
    - He raised the rune while walking and held Magnesis up while walking.
    - He held the Slate in both hands for the scope, standing and sidestepping, with the Slate
      model in his hands.
    - He kept the drawn-bow arms while walking and aiming, and raised his hand to whistle while
      running.
  - Forced aim at 0°, +35°, -35° and +60° turned the arms and upper body level, up and down
    smoothly, with the hips steady.
  - The four multiplayer test targets passed after the mask change.
  - Not checked: the camera rune (no runes in the save), the torch walk, and the bow and arrow
    models together with the turned torso.

## Sword, club, spear, bow, and lock-on playback

- The Windows app and multiplayer animation selector, core, direct invite, and
  WebRTC loopback targets passed. An installed 1.9.0 archive check resolved the
  new clips and verified that proxy sword charge releases have zero planar
  Root motion. A synthetic playback check covered the sword release and gear
  boundary, spear thrust phase interpolation, and the sword charge hold loop.
- Two Windows peers on BOTW 1.9.0 ran at 30 FPS with an RTX 4050 Laptop GPU,
  NVIDIA 610.88, 960×540 output, 50% render scale, and dynamic resolution off.
  The Traveler's Sword, Boko Club, and Traveler's Spear each reached their own
  finisher with sampled phase. The receiver played the sword charge release and
  the spear rush entry, both alternating thrusts, and the charged finisher.
- The Traveler's Bow retained its held idle and walking poses in the trace and
  still entered aim, walking aim, and release. With the equipment stowed, the
  observer received all four neutral lock-on walk directions with sampled phase.
  Local logs and captures are under `build/m25-action-sync/combat-sync-verified-30/`.
- At a 60 FPS cap, the same settings produced about 48 FPS on the sender and
  52 FPS on the observer. The short spear combo reached hit three. Both charge
  sequences, sword and club finishers, held and aiming bow movement, and all
  four lock-on gaits replayed. The full spear combo was covered at 30 FPS.
  Local logs are under `build/m25-action-sync/combat-sync-verified-retry-60/`.

## Remote cooking, campfire, bow, torch, and Slate playback

- The Windows UCRT64 build passed the multiplayer core, animation selector, direct invite,
  and WebRTC loopback tests. The game site and layout checks passed. The installed 1.9.0
  animation check verified the native clip tracks, the four spine variants, and the relocation
  references in the private archive.
- Two Windows Vulkan peers used BOTW 1.9.0, direct WebRTC, scratch saves, a 30 FPS cap,
  a 960×540 window at 50% render scale, a 1400 MiB VRAM budget, and heap copy off.
  The receiving RTX 4050 Laptop GPU used NVIDIA 610.88. The AMD Radeon sender used 25.10.30.02.
- The sender fixture supplied snapshots for three cooking results, all three campfire poses,
  walking and aiming with a bow, raised torch idle and walk, and the requested Slate poses.
  The receiver started the expected native animations, including the raised and lowered bow
  variants. The torch flame rendered and faded in response to the lit flag. The native ELink
  emitter returned effect handles for Magnesis, Stasis, Cryonis, and amiibo.
  Logs and captures are in `build/m25-action-sync/action-evidence-first-30/`.
- The final asset check verified the two stock campfire event clips and the crouch fallbacks.
  The two-peer run used the earlier crouch fallbacks. Normal-play capture of the cooking,
  campfire, torch, and rune states remains unverified. The scratch save could not open the
  rune picker, and subsequent test launches failed to initialize Vulkan.

## Bow aim, shrine exit, and two-handed attacks

- Two Windows Vulkan peers ran BOTW 1.9.0 at a 30 FPS cap with direct WebRTC and copies of the
  saves. Both used the RTX 4050 Laptop GPU on driver 610.88, a 960×540 window at 50% render scale,
  a 1400 MiB VRAM budget, and heap copy off.
- At Oman Au Shrine, the inside observer entered `ShrineExit`. In a separate run the exterior
  observer saw remote Link step off the elevator platform and stop. The Traveler's Bow changed
  elevation while held drawn and kept the last aimed elevation on release. Captures include
  upward and downward aim along with the large-sword swing, finisher and spin and the spear
  thrusts and rush. The receiver logs show those attack clips starting from the sampled phase.
- The final build and the multiplayer core, selector, direct invite, and WebRTC tests passed.
  A local playback fixture covered phase boundaries, weapon rotation through vertical, and
  aim interpolation and reset. The installed archive check resolved all 193 proxy actions
  and checked the shrine resource fallback and large-sword root motion edits.
- Logs and captures are in `build/m25-action-sync/followup-shrine/` and
  `build/m25-action-sync/followup-outside/`. The playable trace used source ID
  `f7049ab8b3b9295f738aa30d0319ed6b4cfa980f` and gamelib `e2e6b0f69da17d4a`.

## M2.5 melee and traversal equipment timing

- The Windows UCRT64 app linked. Multiplayer core, animation selector, direct invite, and WebRTC
  loopback passed. A local playback fixture checked the attack onset boundary, interpolation of gear
  and phase within an activation, the swim loop wrap, and the gear pose at a repeated wall jump.
  All 33 synchronized proxy track lengths matched the installed 1.9.0 animation archive.
- Two Windows Vulkan peers used copied saves, direct WebRTC, BOTW 1.9.0 gamelib `be47daf941612328`,
  a 30 FPS cap, 960x540 at 50% render scale, a 1400 MiB VRAM budget, and heap copy off. Both used
  the RTX 4050 Laptop GPU (610.88). The receiver entered the first three one-handed combo hits
  at normalized phases 0.09, 0.04, and 0.04. A native rightward wall jump exposed a 38-frame
  track and the receiver entered `ClimbJumpRight` at phase 0.09 with the weapon stowed.
  At Oman Au the sender exposed 40-frame swim strokes and a 60-frame dash. The receiver started
  `SwimMove` at phase 0.02 and `SwimFast` at 0.08, corrected the latter at 0.20, and entered
  `SwimDash` at 0.00. The live probe used source ID `20db631c31499765143efe80c4fee9074c0b93b0`.
- The final build also accepts the 36-frame blunt finisher seen in that trace and requires phase on
  both adjacent snapshots before correcting drift. The traces verify playback timing. Visual
  coverage across equipment models and all swim and wall-jump variants remains open.
  Logs are in `build/m25-action-sync/fixture-timing/`.

## M2.5 running and traversal playback

- The Windows UCRT64 app linked. Multiplayer core, animation selector,
  direct invite, and WebRTC loopback passed. A local archive check verified
  all 26 selected 1.9.0 clips, compared the resulting bytes with the expected
  root-channel edits, and rejected a truncated archive. A scratch playback
  fixture checked phase interpolation across the loop and held samples
  at buffer underrun and teleport boundaries. The matching gamelib ID
  was `be47daf941612328`.
- Two Windows 1.9.0 Vulkan peers used copied saves, direct WebRTC,
  960x540 at 50% render scale, a 1400 MiB VRAM budget, and heap copy off.
  The host used an RTX 4050 Laptop GPU (610.88) and the client used AMD
  Radeon Graphics (25.10.30.02). The baseline at 30 FPS recorded a native
  run advancing about 1.22 animation frames per update and the proxy
  advancing about 0.97. See `build/m25-playback-before-run-s484awee/`.
- At 30 FPS near Oman Au Shrine, `build/m25-playback-final-all-ncyyv0dz/`
  recorded fast forward swimming, slow and fast turns in both directions,
  swim dash, and upward and rightward wall jumps on the receiving Link.
  The swim dash advanced about 4 m with zero backwards steps along the
  traced forward axis. The climb-jump trace reproduced a small dip already
  present in the sender's position near the top of the jump. Receiver
  captures `swim-dash.png` and `climb-jump.png` are in `client/build/`.
  In the same run, the median phase error between corrections was 0.92
  animation frames across 39 receiving updates with a valid gait phase.
- The matching source ID in the handoff played Run and Dash at 30, 60, 90,
  and 120 FPS caps on the same receiving proxy. At the 30 and 60 caps both
  peers reached the cap. Median logged host/client FPS at the 90 and 120
  caps were 81/78 and 76/70. Across 220 receiving updates with a valid
  gait phase between corrections, the median error was 1.00 animation
  frame and the 95th percentile was 1.92. See
  `build/m25-playback-caps-wnvfi2p8/`.
- Playback tests used local peers. Packet loss, mixed platforms, and visual
  smoothness of the discrete gait corrections over longer runs remain open.

## M2.5 remote movement and standing-jump playback

- The Windows Vulkan pair used 1.9.0 gamelib `13365c313591b27e` in Tah Muhl Shrine.
  Both used 960x540 at 50% render scale, a 1400 MiB VRAM budget and Vulkan heap copy off.
  The host used an RTX 4050 Laptop GPU (610.88) and the client AMD Radeon Graphics (25.10.30.02).
- The baseline in `build/m25-motion-before-60pw37kg/` recorded eight held position updates
  in sixteen consecutive 30 FPS mid-sprint steps, followed by movement steps as large as
  0.84 m. The network trace itself had no backwards steps. The separate side view in
  `build/m25-motion-model-3wxkvrdi/` shows the body passing the shield and axe during a
  sprint despite agreement between the actor and equipment matrices. The
  `build/m25-motion-idle-uk4r9qkc/` capture with the same movement applied over Idle and
  the `build/m25-motion-root-ttjxvfes/` clip-curve experiment isolated animation root translation.
- The final run in `build/m25-motion-final-3aoo7r_x/` used source ID
  `0724ac48f6da300ff33bfefb442ce2117dd955fc` and protocol 5. Sprint captures show the
  Wooden Shield and axe beside the running proxy at 30, 60, 90 and 120 measured FPS.
  The receiver recorded zero held or backwards steps in 155 mid-sprint updates across the
  four caps. At 30 FPS, the standard deviation of velocity between updates fell from
  10.30 to 0.06 m/s. This compares the same 4.8–9.5 m window along the run.
- Three standing jumps at each cap produced twelve native jump activations and twelve
  remote starts. The receiver called playback at normalized phases between 0.0157 and 0.1378.
  Standing shield guard still played, and Leave and same-slot rejoin retired and restored the
  proxy and shield. The test used copied saves, scratch settings and an isolated clipboard.
- The 30 FPS replay in `build/m25-motion-udp-rdowc22g/` used the existing test transport to
  drop every fifth application datagram and delay the others by up to 45 ms. It recorded zero
  held or backwards mid-sprint steps, three jump starts and shield guard. After Leave, the
  rejoin timed out before the client sent a new lobby handshake.
- The local resource check resolved all 96 clips and confirmed that only the four
  locomotion curves changed. A truncated archive was rejected. A synthetic playback check
  covered duplicate and older samples, a dropped sample, buffer underrun, timestamp wrap,
  gear angle wrap, repeated activation and same-area teleport.
- Windows app link, multiplayer core, eight-peer direct invite and WebRTC loopback passed.
  The ignored `build/m25_motion_probe.py` and `build/m25_run_motion.py` reproduce the
  instrumented route with `SWMP_MOTION_VARIANT=motion-final`.

## M2.5 animation clip progress probe

- Two Windows 1.9.0 scratch games used gamelib `13365c313591b27e`, source ID
  `c3c71f0f65dcf665b4f3ba417fd05ef3dc8ddf7f` and direct WebRTC at the 30 FPS cap near Oman Au.
  Both used 960x540 at 50% render scale, a 1400 MiB VRAM budget and Vulkan heap copy off.
  The host used an RTX 4050 Laptop GPU (610.88) and the client AMD Radeon Graphics (25.10.30.02).
- The read-only probe found matching frame counters on the native player and remote proxy.
  They advanced by about one frame per update and saturated at frame 10 for the standing
  jump. Both counters reset for the next activation. Walking also had advancing and wrapping
  counters. The native Move blend and the proxy's standalone walk clip advanced at different
  rates. Evidence is in `build/m25-traversal-527z85m4/`.
- The seek probe compared three received jumps. The first was a control. On the other two,
  the instrumented proxy wrote frame 7 into one candidate counter at about frame 2.
  The next update advanced to about frame 3 and overwrote the write in both cases. The three
  jumps returned to idle. The counters are observations and an in-place seek path remains open.
  Evidence is in `build/m25-traversal-esf2zqlh/`.
- The playback-start probe varied the second float argument to the existing play call over
  three received jumps. The default advanced from about frame 1 on the first observed update.
  Passing 0.5 advanced from about frame 6 on the first update and continued at about one
  frame per update. Passing 2.0 clamped to frame 10. The test confirms a normalized starting
  position for this clip. Evidence is in `build/m25-traversal-ctb9u26x/`.
