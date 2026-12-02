# Movement and animation playback


## Chest openings

- **Native states (1.9.0).** `Player.baslist` has `GetTreasurebox_Unlock`, `_Unlock_Conductor` (the
  Slate in the other hand), `_Kick` and `_Kick_Damage`. The last is the barefoot kick, where Link
  grabs his foot. Each selects `Crouch` or `default`. The crouched branch picks FootL/FootR by the
  toes. The crouched kicks both use `Demo_Get_Punch_Treasurebox_Damage_Squat_Foot*`. The default
  branch blends the chest clip with `Nml_Wait_LookD`, and the base track reports the latter once the
  clip ends, while the state stays.
- **Proxy.** `ChestOpen`, `ChestOpenSlate`, `ChestKick` and `ChestKickHurt` come from the `native`
  column. The six crouched clips are variants through `swmp_proxy_action_clip`, as the glide leans
  are. After the clip the base track reports the wait, so `sample_action` keeps the variant the state
  started with (`local_chest`) until the state changes. Shrine chests use the Slate state, and
  trousers decide between `Kick` and `Kick_Damage`, both chosen by the event. Durations for phase sync are 44 frames (open, Slate open, kick and the crouched opens), 65
  (barefoot kick) and 62 (crouched punch). The pack is 323 files.
- **Crouched turn.** The chest event first turns a crouched Link in `DemoTurn`, with a squat base
  clip (`Squat_Wait_Foot*` or `Demo_Turn_SquatFoot0_45LR`). `sample_action` sends `CrouchIdle` for it.
  Unknown states otherwise fall back to `Idle`, and the remote Link stood up for about 0.2 s.
  A 14-frame crouch-walk from the FootL crouch stops on `Squat_Wait_FootR`, which selects the FootR
  clips.
- **New remote Links wait out local events.** A local event or the pause menu stops actors before
  their first animation update, so a proxy created then shows its bind pose (a T-pose) until the
  world runs again. `rt_mp_presence_tick` does not create a remote Link while `framepace_in_event()`
  or `framepace_paused()` is true. An existing one stays, frozen in its last pose like native actors.
- **Protocol 24.** Ten new actions at the end of `SwmpProxyAction`.
  [Verification](../testing/playback.md#chest-openings)

## Guard hops, glide leans, held bow, rune casts, and the swing trail length

- **Protocol 23.** 23 new actions at the end of `SwmpProxyAction`, and the trail length in bits 3–7 of
  the weapon-state byte (`blur_length`, units of `SWMP_BLUR_LENGTH_UNIT` = 0.0005, valid only with the
  trail bit). The snapshot size is unchanged. No site change, so the gamelib ID is unchanged.
- **Native trees** (from `GameROMPlayer.sbactorpack` in `TitleBG.pack`, dumped with the local
  `build/m28-bombs/tools/aamp.py`). `Player_Step`, `Player_StepLand`, `Player_BackJump` and
  `Player_BackJumpLand` blend the hop clip with an arm layer picked by the drawn weapon and by
  "has a shield" (selector parameter 30). One-handed sword with a shield: `Sword_Guard_Wait` on `ArmLR`
  for the hops, `Sword_Lockon_Wait` on `HandLR` for the backflip. Sword alone: `Sword_Lockon_Wait` on
  `ArmR`. Large sword, spear and bow have their own layers, not covered.
- **Guard hops.** `swmp_proxy_guard_hop` maps `Step*`/`StepLand*`/`BackJump`/`BackJumpLand` to the
  `GuardStep*`/`GuardBackJump*` layered states. The sender applies it after `sample_step` when
  `weapon_in_hand`, a shield is equipped and the weapon family is `SWORD`.
- **Glide leans.** `Player_ParashawlGlide` blends `Float_Float` with `Float_Float_R/F/L/B` by stick
  angle and size. The sender's base clip names the strongest lean, so `swmp_proxy_action_clip` maps
  `Glide` to `GlideLeft/Right/Forward/Back`. `glide_action()` keeps the gliding flag, the paraglider
  alias and lean-to-lean blends (10 frames) for all five. The actor bank (roll from turn rate) is now
  sent only for the straight `Glide`, since the lean clips tilt Link themselves. The `_Kokko` leans
  (holding a Cucco) stay on `Glide`.
- **Held bow.** Native `MoveUpper`/`WaitUpper` use, for a bow with arrows, `A_Pose_Bow_Wait` (walk and
  idle) and `Bow_Move_Run_Upper` (run) on `ArmLR`. The proxy used `BowNoArrow_Move_Run_Upper` over the
  walk even while the sender ran, and `A_Pose_BowNoArrow_Wait` for the idle, both one-handed. `BowWalk`
  and `BowHeld` now use `A_Pose_Bow_Wait`, and the new `BowRun` plays `Bow_Move_Run_Upper` over
  `Nml_Move_Run`. The sender splits them by speed through `sample_motion`. `BowBattleEnd` also uses
  `A_Pose_Bow_Wait`. A bow without arrows (native `Empty`: `BowNoArrow` clips on `ArmL`) is not
  separated.
- **Rune casts.** `Player_ItemCommonStart` blends `Item_IceMaker_Start_{R,F,L,B}_HandL` and
  `_{B,BR,R}_HandR` by the target's direction. The proxy always played `F_HandL`, so the Slate (placed
  from the sender's pose) and the stowed gear left the proxy's hands. Six new `RuneCast*` actions map
  from the base clip, and all seven casts send their phase (31 frames). `ItemBombStart` keeps
  `RuneCast`.
- **Swing trail.** After emitting `Blur_Default`, the native player writes a per-swing length to
  `event+0x100` and sets `0x100` in `event+0x180` (`0x70015202ac` onward: length = a swing value / 1000,
  measured 0.0043–0.005 for a Traveler's Sword). The alias's event kept 0 there. The sender now sends
  that length and the receiver writes it with the flag right after its emit (`set_blur_length`).
- **Pack size.** `multiplayer_romfs.c` logs `remote Link pack: N files`. It is 313 and the proxy loads
  on Linux, so the old 206-file note in `animated_proxy_pack` no longer reflects a hard limit.
  [Verification](../testing/playback.md#guard-hops-glide-leans-held-bow-rune-casts-and-the-swing-trail-length)

## Held weapon on the hand, slope slides, and armor cloth coverage

- **Why the weapon floated.** `move_on_hand` places the weapon alias from the proxy's `Weapon_R` read
  during the presence tick. In the skinning hook, the proxy's palette already matches that placement.
  The weapon's bone 0, however, still equals the placement from the previous tick: its model copies the
  actor matrix one tick late. A fast large-sword swing moves the hand 0.1–1.9 m per frame at the
  low frame rates of two local peers.
- **Fix** (`runtime/multiplayer_presence.c`). `HandPlayback` per peer, under `ragdoll_lock`:
  - `move_on_hand` records the proxy and weapon skeletons, this tick's placement and the previous one,
    and sets `hand_peers`. Any other weapon placement, retirement or reset clears it.
  - `rt_mp_ragdoll_palette` copies the proxy's `Weapon_R` world matrix when the proxy's skeleton
    arrives, tagged with `palette_frame` (incremented each presence tick).
  - When the weapon's skeleton arrives in the same frame, and its bone 0 still sits at the previous
    placement (within 1 cm), every weapon bone is multiplied by `hand × previous⁻¹`.
  - No new site. Gated to 1.9.0 with `mp_ragdoll_palette`, like ragdoll and aim.
- **Slide.** `swmp_proxy_slide_action` (`runtime/multiplayer_assets.c`) maps any `Slide*` state from its
  base clip: `Slide_B*`/`Slide_Land_B*` faces back, `_Brake` brakes, `SlideLand` lands. Six actions
  (`SlideForward`, `SlideBack`, `SlideBrakeForward`, `SlideBrakeBack`, `SlideLandForward`,
  `SlideLandBack`) play the 50-degree clips with `ROOT_TRANSLATION` removed. `SlippingDown` (tumble) is
  separate. Protocol 22.
- **Cloth coverage.** The cloth copy from the previous checkpoint is generic. Every armor pack whose
  native actor has `Physics/*.hkcl` or `.bphyssb` gets them (317 packs, including `Armor_Default_Head`).
  [Verification](../testing/playback.md#held-weapon-on-the-hand-slope-slides-and-armor-cloth-coverage)

## Slope gaits, large-sword charge styles, swing trails, and armor cloth

- **Slope gaits.** Native `Move` blends the level gait with 45-degree clips on steep ground:
  `Nml_Move_Walk_Slope_U45`/`D45`, `Nml_Move_Run_Slope_U45`/`D45`, `Nml_Move_Dash_U45`/`D45`. All
  are 24 frames, and their Root moves on Y as well as Z, so the in-place archive removes
  `ROOT_TRANSLATION`. Six new actions (`WalkUp` … `DashDown`). The sender's `sample_slope`
  (`runtime/multiplayer_presence.c`) measures rise over horizontal run in 100–300 ms windows for
  plain `Walk`, `Run` and `Dash`. It enters the slope clip at a grade of 0.32 (about 18°) and leaves
  it below 0.21 (about 12°). Run and sprint slopes keep the 24-frame phase (`running_action`). Held
  materials keep the level carry gait (`swmp_proxy_carry_action`). The torch, rune and bomb gaits are
  unchanged. The proxy cannot weight a blend, so the lean is all-or-nothing.
- **Large-sword charge styles.** Two-handers have three charge styles in the native AS:
  - The spin (`CutChargeLswordSpin`), already covered.
  - Katana (Windcleaver, Eightfold Longblade): `CutChargeWait` plays `Lsword_Katana_Charge` (40)
    then `Lsword_Katana_Charge_Wait` (48 loop), and `CutCharge` releases with
    `Lsword_Katana_Attack_Charge` (48).
  - Fan (Korok Leaf): `Lsword_Uchiwa_Charge` (40), `_Charge_Wait` (48),
    `Lsword_Uchiwa_Attack_Charge` (18).
  The large-sword `CutChargeWait` used to fall through to Idle, and every `CutCharge` played the
  spin finisher. `CutChargeWait` now maps to `KatanaChargeReady`, and the base clip picks the start,
  loop or fan variant through `swmp_proxy_action_clip`. `CutCharge` picks the katana or fan release,
  or `AxeChargeTired` (`Lsword_Attack_Charge_Tired`, 75), for running out of stamina mid-spin.
  `large_sword_charge` adds these to the clip-matched melee in `sample_traversal_phase` and to
  `grounded_melee` for the tight phase correction.
  - Not covered: `Lsword_Attack_Ninja`, `Lsword_Attack_Dash`, jump attacks and `_Advance`
    large-sword variants.
- **Swing trail.** The player, not the weapon, emits `Blur_Default` on the equipped weapon's ELink
  user (1.9.0, `0x70015202ac`). It keeps the handle at `GameROMPlayer+0x780` (event) and `+0x788`
  (id), valid while the event's `+0x20` equals the id. The sender sets `weapon_blur` (bit 2 of the
  weapon-state byte, **protocol 21**). Melee weapon aliases now carry the weapon's native ELink user
  in both `ActorInfo` (`elink`, read into `SwmpGearModel.elink`) and the actor link. Native XLink
  builds the instance from `ActorInfo`, so the actor link alone did nothing. The receiver emits
  `Blur_Default` on the alias while the flag is set (`update_gear`), and `update_effect` fades it
  when the flag clears. The lit torch keeps its fire.
  - The native emit also writes `event+0x100` (about 0.007–0.01, flag `0x100` in `+0x180`) and sets
    the owner in the object at `+0x190` to the player. The receiver leaves those alone; the trail
    still renders.
- **Armor cloth.** Armor aliases used dummy physics, so hoods, caps and capes stayed rigid. Each
  `SwmpArmorAsset` now records the first native actor for its model (`native`). The RomFS build
  reads that pack (TitleBG for the defaults) and copies its `Actor/Physics/<user>.bphysics` plus
  every `Physics/` file (`.hkcl` cloth, `.bphyssb` support bones) into the alias, with the native
  `PhysicsUser`. Armor physics has no rigid bodies. The game builds no physics object (`actor+0x578`
  stayed 0) until the alias also uses the `MapConstActive` profile, in both `ProfileUser` and
  `ActorInfo` (`ActorAlias.active`). Then head and upper get physics objects like the native armor
  (the lower piece has none natively either). `animated_proxy_pack` takes up to four extra files.
- Pack sizes: proxy 284 files, cloth armor 284. Both spawn in 1.9.0 (the old ~206-file note no
  longer holds; the pack already had 271).
  [Verification](../testing/playback.md#slope-gaits-large-sword-charge-styles-swing-trails-and-armor-cloth)

## Battle stance, layered upper-body states, held weapon, and bow torso

- **Battle stance.** After an attack, the native base state is `WaitAttention` playing
  `Nml_LockonBattle_Wait` (36-frame loop, about 2 s), then `Wait` playing `Nml_LockonBattleToWait`
  (10 frames). The arms come from `WaitAttentionUpper` (`Sword_Lockon_Wait`, `Lsword_Lockon_Wait`,
  `Spear_Lockon_Wait`). The sender reads the base clip for `Wait` and `WaitAttention`, and
  `swmp_proxy_battle_action` turns the drawn ready pose into `*BattleWait` or `*BattleEnd`. The bow
  keeps `BowReady` (`BowNoArrorw_Lockon_Wait`) and gains `BowBattleEnd`.
- **Layered states** (`layered_actions` in `runtime/multiplayer_assets.c`). These native upper clips
  keep standing legs, so they now play over a gait:
  - `Horse_Call_Squat` over `Squat_Wait_FootL` / `Squat_Move_Walk` (crouched whistle; it used to stand
    Link up).
  - `Item_IceMaker_Ready` over walk and run (Cryonis, Stasis, amiibo), `MagneCatch_Wait` over walk.
  - `Item_Scope_Ready` over `Nml_Lockon_Wait` and the four `Nml_Lockon_Walk_*` gaits. The native
    scope plays `ItemScopeReady` in the upper slot over `WaitAttention` / `MoveAttention`.
  - The scope shows the Slate model with no effect (`SWMP_RUNE_SCOPE`). The camera rune is assumed
    to share `ItemScopeReady`; that is not checked.
- **Bone masks.** The `BlenderBone` names come from the global `Actor/ASSetting.bassetting` groups:
  `ArmLR`, `ArmL`, `ArmR`, `ArmLR_Half`, `Lift`, `Upper`, `HandLR`, `ArmLR_SpineHalf`, `SpineHalf`
  and others. There is no `Spine` group, and a missing name plays the gait alone. `SpineHalf` leaves
  the arms out, so every older layer that used it lost its upper clip's arms (walking aim and its
  pitched variants, held bow, walking whistle, torch walk and run). Masks now in use:
  - `Upper`: walking aim, raised rune, scope.
  - `ArmLR_SpineHalf`: walking whistle, crouched whistle, Magnesis.
  - `ArmLR`: held bow, torch, battle stance.
- **Held weapon on the hand bone.** A drawn weapon's matrix equals local Link's `Weapon_R` bone
  (bone 50) exactly: identity rotation, 0 mm. On the back it is 743 mm away. The sender sets
  `weapon_in_hand` when they match. The receiver stores the proxy's `Weapon_R` in model space
  before moving the actor (`sample_proxy_hand`), then places the weapon from the current transform
  (`move_on_hand`) instead of the separately interpolated pose. The plain attack clips have no Root
  motion, so position was not applied twice.
- **Bow torso.** With the palette hook (`mp_ragdoll_palette`), aiming plays the level clips. The
  sender's arrow elevation is applied by rotating the body and armor bones below `Spine_1` and
  `Spine_2`, half at each joint, about Link's lateral axis (`update_aim`, `apply_aim_palette`).
  Positive pitch is up (sender stores `-arrow pitch`). The ±0.61 rad pitched clips remain the
  fallback when the hook is unavailable.
- **Protocol 19.** The old torch byte is a weapon-state byte (bit 0 lit torch, bit 1 weapon on the
  hand bone). `SWMP_RUNE_SCOPE` was added, and older peers reject unknown rune values.
- **Actor pack file limit.** BOTW 1.9.0 failed to create the proxy from a pack of 215 files, while
  206 worked (a 64 KB padding file did not matter, so the limit is the file count). Actions whose
  AS bytes are identical now share one file through the ASList `Filename`. The pack is at
  about 204 files after this change, so check the count before adding more actions. The SFAT node
  count is now written as 16 bits.
  [Verification](../testing/playback.md#battle-stance-layered-upper-body-states-held-weapon-and-bow-torso)

## Sword, club, spear, bow, and lock-on playback

- The 1.9.0 sampler reads the active base track's skeletal clip name alongside
  its frame and duration. Sword, blunt sword, and spear states can share a
  duration while playing different clips. The match also distinguishes windups
  from ready loops in `CutChargeWait`, and the spear rush entry from the
  alternating thrusts in `CutCharge`.
- The proxy archive removes planar Root travel from the sword charge releases
  and advancing melee clips. The receiver uses the delayed position samples for
  that displacement. Grounded one-handed attacks now use the same tighter
  phase corrections and weapon rotation interpolation as two-handed attacks.
- Natural `WaitUpper` and `MoveUpper` preserve the held bow pose. The bow model's
  `Equiped` animation identifies a bow in hand even as it swings through the
  walking cycle. The receiver layers the native bow pose over the idle or walk.
  Neutral lock-on walks use the native directional gait when identified and
  use facing-relative movement to select a direction when the gait is blended.
  [Verification](../testing/playback.md#sword-club-spear-bow-and-lock-on-playback)

## M2.5 melee and traversal equipment timing

- Grounded sword, large-sword and spear swings, combo hits and charged attacks sample the 1.9.0
  base track's phase. The blunt sword finisher's 36-frame track maps proportionally to the proxy's
  33-frame finisher. Swim idle, strokes, turns, lock-on movement and dash also sample phase once
  the proxy variant is selected. Wall jumps sample after displacement selects the direction.
- The receiver holds the last gear pose until a phase-tagged one-shot starts, then starts the body
  without a default blend. Between snapshots from the same activation it corrects drift above
  two animation frames on the body and armor. Swim phase interpolation wraps at the loop boundary.
  The snapshots keep their existing protocol 12 format.
- Coverage depends on a recognized native track length. Swim blends and wall-jump foot variants
  still use representative clips.
  [Verification](../testing/playback.md#m25-melee-and-traversal-equipment-timing)

## M2.5 running and traversal playback

- Stowed equipment follows the sender's sampled transforms while the proxy
  plays a standalone gait. At 30 FPS, one native run advanced 1.22 animation
  frames per update while the remote clip advanced 0.97. The sprint
  difference was larger. The sender now includes the phase when the active run
  or sprint track is 24 frames. Playback interpolates across the loop boundary
  and re-aligns the body and skinned armor when drift exceeds two animation
  frames. This uses the existing normalized start argument. It still makes
  discrete corrections and uses the existing protocol 11 snapshot fields.
- The swim dash had 5.5 m of authored forward motion and the upward wall jump
  had 2.7 m of vertical motion. Applying these on top of networked positions
  displaced the body from its independently placed shield. The proxy archive
  now removes planar travel from the swim dash, planar travel and yaw from the
  four swim turns, and translation from the wall step and jump clips. Swim
  height and limb motion are retained. Native Link uses the installed archive.
- See the [test record](../testing/playback.md#m25-running-and-traversal-playback)
  for measurements, capture paths, and the remaining coverage.

## M2.5 remote movement and standing-jump playback

- The passive proxy played locomotion clips whose Root bone included forward translation. The
  sprint clip travels about 3.7 m in one cycle. The shield and axe used the networked root, so the
  body ran ahead of them and snapped back when the clip looped. A diagnostic sprint with Idle
  showed the same position updates with the gear beside the body.
- The 1.9.0 virtual RomFS now supplies an animation archive for the proxy with the planar Root
  curves removed in walk, run, sprint and crouch locomotion. The installed archive still serves
  native Link. The proxy archive retains vertical root motion and the remaining clip data.
- Protocol 5 adds source sample time, animation activation and phase to the snapshot. Both peers
  need the matching build. The receiver interpolates the body and compatible gear poses on the
  same delayed timeline. When an equipped item's pose is temporarily unavailable it carries the
  last valid relative offset with Link. Standing jumps use the tracked native frame to start
  the matching clip at the sampled phase.
- The matching Windows launcher is `build/m25-build/Play-M25.cmd`. See the
  [test record](../testing/playback.md#m25-remote-movement-and-standing-jump-playback) for coverage.

## M2.5 animation clip progress probe

- The playback probe used source ID `c3c71f0f65dcf665b4f3ba417fd05ef3dc8ddf7f`
  and 1.9.0 gamelib `13365c313591b27e` on both peers.
- On Windows 1.9.0, the native player and passive proxy exposed advancing frame counters
  that reset for repeated jumps. The engine overwrote writes to the mirrored counters.
  The second float argument to the existing animation play call starts the clip at a
  normalized position. Passing 0.5 started the 10-frame jump halfway through at normal speed.
- In stage 4, start with a standing-jump timing slice. Verify the track read for the matching native clip,
  then carry its start phase and activation identity in snapshots. Use the normalized start
  argument on activation and test delayed snapshots and repeated one-shots before expanding.
- The ignored `build/m25_phase_probe.py` builds the read-only fixture. Use
  `SWMP_PROBE_APP=build/m25-build/phase-probe/savagewind.exe` and
  `SWMP_TRAVERSAL_ROUTE=build/m25_phase_route.txt` with `build/m25_run_traversal.py`.
  The seek probe uses `build/m25_phase_seek_probe.py`, the `phase-seek-probe` executable directory,
  and `build/m25_phase_seek_route.txt`. The normalized-start probe uses `build/m25_phase_rate_probe.py`
  and the `phase-rate-probe` executable directory with that same route.
  See the [test record](../testing/playback.md#m25-animation-clip-progress-probe).
- See [remaining animation work](../NEXT.md#remaining-animation-work) for playback, traversal,
  weapon families, shield, bow and appearance coverage.
