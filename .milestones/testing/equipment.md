# Melee weapons and equipment groundwork


## Cryonis pillars

- Setup (2026-12-01): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `a1809497cc783673`
  (341 sites, regenerated), 30 FPS cap, two local peers at 50% render scale, `save_full`, `FLAGS`
  with the rune flags and `PlayerEquipItemType=4`. The host stood in the Plateau pond around
  (-892, 202.7, 1878). It held L and raised pillars with `fx ice` (the native creation without the
  water check). Runs `build/m28-bombs/ice2`…`ice6` (`ice_duo.py`).
- Checked:
  - On land (`ice2`) the native pillar broke within 4 s. The receiver logged the owner's break and
    broke its copy.
  - On water (`ice3`) the pillar stayed. The client's copy was at (-888.97, 202.28, 1888.36) against
    the owner's (-888.97, 202.26, 1888.36). The client's manager count stayed 0.
  - Collision (`ice5`): the client stood on the host's pillar at y 206.24. After `fx icebreak 0` on
    the host, the client's copy played the native shatter and the client fell into the water
    (y 202.73).
  - Receiver break (`ice6`): from that pillar the client held L, aimed east at the host's second
    pillar and pressed A. The client logged `broke peer 0's Cryonis pillar 2`, and the host logged
    `peer 1 broke local Cryonis pillar 2` and `local Cryonis pillar 2 broke` (client t=99.0,
    host t=99.1).
  - No crash or fatal line in any log. `remote Link pack: 323 files`, 306 item aliases.
- Not checked: a weapon hit on a peer's pillar (the swing in `ice5` faced away), a native cast at
  water, three peers, the receiver's view when the owner's pillar breaks out of its range, and
  Windows.
- Follow-up (2026-12-02), three peers (`ice7`…`ice12`, `THIRD=1`):
  - Real cast: the host stood on a fixture pillar, held L with Cryonis, looked down at the water and
    pressed A. The new pillar was at (-887.98, 203.67, 1883.39) on the host, the client and the third
    peer (third 203.69).
  - Sword: the client swung four times from the edge of one host pillar at the next (gap about
    0.8 m, `ice9`), and the host swung at its own (`ice10`). Neither broke, so sword hits do not
    break pillars natively.
  - Blast (`ice10`…`ice12`, client flags `PlayerEquipItemType=0`): the client put a bomb on the host's
    pillar and detonated it. The client logged `broke peer 0's Cryonis pillar 2`, and the host logged
    `peer 1 broke local Cryonis pillar 2`. In `ice12` the bomb rolled, and both pillars broke on the
    client. The host broke both, and the third peer logged `remote Cryonis pillar 1/2 from peer 0
    broke`.
  - `ice11`: the third peer's copy of pillar 2 disappeared right after the blast without a log line.
    Not reproduced. Removals of a peer's pillar copy now log their reason.
  - `ice8`: a pillar raised 2.6 m from another broke itself at once and pushed the first up 0.35 m.
    Receivers kept the first at its spawn height.
- Follow-up fixes (2026-12-02, same setup, `push1`…`push4`, `blast1`):
  - Push (`push4`, 5 cm tolerance): the host raised a pillar, then another 2.6 m away, which broke
    itself and pushed the first from y 202.26 to 202.64. The client logged four moves (0.05–0.08 m)
    during the push. Its copy ended at 202.67 and was not moved again in the next 10 s. The client
    stood on it (y 206.67) and fell to 202.73 when the host broke it.
  - Break in the marking sample: in `push2` the client's copy of the self-breaking pillar was removed
    ("out of range": the empty slot) instead of breaking. With the fix (`push3`, `push4`) the client
    logged `remote Cryonis pillar 2 from peer 0 broke`.
  - Three peers (`blast1`, as `ice12`): the client's Remote Bomb broke both host pillars. The client
    claimed both, the host broke both, and the third peer logged both copies breaking. No pillar was
    moved.

## Remote Bomb rune

### Native blast on receivers

- Linux, BOTW 1.9.0 with DLC, Fedora 45 (KDE), NVIDIA RTX 4050 Laptop GPU with driver 620.73.04
  (the AMD 680M was not used). The game code was regenerated in a Fedora 45 Podman image and
  linked into gamelib `1c66827b18bd503a` (338 sites). Two local peers ran the fixture exe from
  `build/m28-bombs/` with scratch data roots, a synthetic default save
  (`SAVAGEWIND_TEST_WARP=plateau`, the rune flags through `SAVAGEWIND_TEST_FLAGS`, hour 12),
  50% render scale, dynamic resolution off, hidden windows.
- Single-instance probes (not the change itself):
  - The native blast (L, R, L) shows the sphere.
  - Emitting `Chemical_Explosion`, `Chemical_Fire` or `Chemical_Electricity` on the held bomb
    through `searchAndEmit` showed nothing. The event's matrix and scale stayed zero.
  - The same emit followed by the matrix, unit scale and `event+0x180 |= 8` played the full sphere
    on the held bomb.
  - A gdb watchpoint on a native blast's event found the writer `0x700159f8a8`, called from the
    chemical manager right after the emit.
- Two peers with the change, host throwing and detonating, client watching (`duo2`–`fps60`):
  - Round bomb thrown: sphere at the blast point (`duo2/client/throw_blast_*`).
  - Cube thrown: sphere (`duo3`). Round bomb detonated about 0.7 s after the throw, mid-flight:
    sphere (`duo6`).
  - 30 FPS cap (measured 19–30 FPS on the client) and 60 FPS cap (34–60): the same sphere and
    blast points (`fps30`, `fps60`).
  - No leftover bomb model after the blast. No crash or fatal line in any peer log.
- A held bomb has only Drop and Throw prompts, so no in-hand detonation was possible. A detonation
  0.3 s after the throw was ignored by the game. The alias fallback did not run.
- Not checked: Windows, sound.
- The four multiplayer test targets (in the container), `test_game_sites.py` (55 checks),
  `test_layout.py` (59 checks) and `git diff --check` passed.

### Native blast with three peers, Lv2 and a carried bomb

- Same machine, build and settings as the two-peer runs below (gamelib `1c66827b18bd503a`, no code
  change since). Three local peers on the RTX 4050 Laptop through `build/m28-bombs/trio.py`, 30 FPS
  cap, Lv2 runes through `SAVAGEWIND_TEST_FLAGS`. Measured 21–30 FPS on the receivers and 14–31 FPS
  on the host.
- Thrown Lv2 round bomb (`trio1`): the client and third peer logged `RemoteBomb2` in hand, then the
  stock actor, then the blast at the same point (−1032.6, 252.3, 1802.4). Both showed the full
  sphere (`trio1/{client,third}/throw_blast_*`). A second host bomb and a client bomb also reached
  every other peer with matching points.
- Carried Lv2 cube (`trio2`, `trio3`): the host made a cube and put it down. The client moved onto
  the host and picked it up (`carrying peer 0's Remote Bomb 1`). The host detonated it about 3 s
  later.
  - The client and the third peer logged the blast at −1041.6, 252.0, 1812.1, the client's hands.
    Both showed the sphere there (`carry_blast_*`), and the third peer saw the client ragdoll.
  - The client lost hearts and was thrown about 10 m. It was standing again 3.5 s later.
  - In `trio2` the client pressed L about 4 s after the blast, while still getting up, and no bomb
    appeared. In `trio3`, after 8 s, the client's own bomb was created, thrown and detonated on the
    first try, and the host and third peer logged it.
  - The host stood at the blast point, so its own blast moved it into the plateau overlook
    trigger. It then played that cutscene (`SDemo_D-6`), which the synthetic save had not seen.
    That is the test save's story state, not the change.
- A put-down round bomb rolled about 15 m downhill before the client could pick it up (`trio1`),
  so the carry runs used the cube.
- All peers stayed up. No crash or fatal line in any log.

### Third peer, carried round bomb, Lv2 and frame rates

- The claim-pose fix in `runtime/multiplayer_presence.c` is uncommitted. The Windows app rebuilt
  against gamelib `7fabf547b7759883` (BOTW 1.9.0). The multiplayer core, animation selector, direct
  invite and WebRTC loopback tests passed.
- `build/m27-bombs/trio.py` ran local peers with dynamic resolution off. The rune flags came from
  `SAVAGEWIND_TEST_FLAGS`. Host and client used the RTX 4050 Laptop GPU (driver 610.88). The third
  peer used the AMD Radeon integrated GPU.
- Three peers at 30 FPS (`trio2`, `trio3`, `round1`):
  - The host created, threw and detonated a cube. Both other peers logged the blast at the same
    point.
  - The client carried and threw the host's cube, and the host detonated it. Before the fix, the
    third peer received the held cube at 251.5 m, sinking to 250.8 m, while the owner placed it at
    251.82 m (`trio2`). After the fix, the third peer received 251.82 m throughout (`trio3`).
  - The host carried the client's round bomb after it rolled about 10 m downhill, then threw it.
    The client detonated it, and all three peers logged the blast at −1053.4, 1827.9. The observer
    received the held bomb at 251.18 m, matching the owner's follow.
- Lv2 at 30 FPS, two peers (`lv2a`): `RemoteBombCube2` and `RemoteBomb2` appeared on the receivers
  as the alias in hand, then the stock actor after release, then the blast.
- 60, 90 and 120 FPS caps, two peers (`fps60`, `fps90`, `fps120`): the host's cube, the client
  carrying the host's cube, and the host carrying the client's round bomb all completed, with
  matching blast points. Both peers ran on one laptop GPU and measured 45–55 FPS, so the caps were
  not reached. The first 60 FPS attempt lost the host's Vulkan device during boot, before any input,
  after a 494 ms vsync stall. The rerun passed.
- Not checked: Linux, the native blast effect, receiver sound, and the owner's own view of a carried
  bomb after the fix.

### First two-peer runs

- The Windows app built from the working tree. The multiplayer core, animation selector, direct
  invite and WebRTC loopback tests passed, including new item flag and bomb state cases.
- Test saves are scratch copies of the local save with `IsGet_Obj_RemoteBomb`,
  `IsGet_Obj_RemoteBombCube`, `IsGet_Obj_DRStone_A_01` set to 1 and `PlayerEquipItemType` set to 0
  (round) or 1 (cube). The rune items are not pouch entries, and the loader drops them from `PorchItem`.
- Two local peers on BOTW 1.9.0 (gamelib `7fabf547b7759883`) ran on the Great Plateau at a 30 FPS cap
  with dynamic resolution off. The host ran at 960×540 and 50% render scale, the client at 1600×900
  and 100%. Both used the RTX 4050 Laptop GPU (driver 610.88) and measured 30 FPS. The host used the
  cube and the client the round bomb. The fixture exe adds test commands and logs only.
- Verified in the final run (`build/m27-bombs/duo11/`) and the earlier runs (`duo4`–`duo10`):
  - The host created, held, walked with, threw and detonated a cube. The client saw the Slate
    during creation, the cube steady above the proxy's head with the arm raised, the throw, the cube
    in flight, and the blast. Close side view: `duo9/client/h1-hold.png`–`h3-walk.png`.
  - The client stood on a cube the host put down. The host detonated it. The client lost 2 of 3
    hearts and was thrown about 11 m (`duo4/client/b3-after.png`).
  - The client picked the host's cube up with the native prompt, walked, and threw it. The host's
    cube followed the claim through hold, walk and flight. The host detonated it, and the blast was
    where the client's throw landed: −1042.7, 1824.9 on both peers (`duo5`, `duo6` logs).
  - The client created, threw and detonated a round bomb. The host saw the alias in hand, the
    stock bomb after release, and the blast.
- **Known gaps.** Receivers show the `Explode` dust puff and a small `BombAppear` burst, not the
  native blue sphere. Explosion sound on receivers was not checked. The owner's own bomb shows only
  its glow trail while a peer holds it (the model is drawn again in flight). A third peer, a round
  bomb carried by a peer, the Lv2 bombs, other frame rates, and Linux are unchecked.

## Paused drop owners and repeat equipment pickups

- The Windows build, game-site, layout, multiplayer core, animation selector,
  direct invite, and WebRTC loopback checks passed.
- Three local Windows peers ran BOTW 1.9.0 at a measured 30 FPS, 960×540,
  50% render scale, dynamic resolution off, and Vulkan heap copy and overlap off.
  The host and dropper used an RTX 4050 Laptop GPU with driver 610.88. The
  observer used Radeon graphics with AMD driver 25.10.30.02.
- The client dropped an unequipped Tree Branch from the inventory and stayed
  paused. The host saw the native notification and received one branch at
  400 durability. Its pouch slot and live actor both became equipped. The
  observer lost the world drop before the client resumed. The host then threw
  the branch without opening the inventory.
- The client held and released one of three Apples, then paused. The host
  received one Apple while the client was paused and the observer lost its copy.
  The client kept two Apples. Resuming the donor and pressing Take again left
  the counts unchanged. The replay used scratch saves.
- Dropping an already equipped branch from the inventory queued its native
  release until menu exit. The pickup replay kept the donor paused after
  dropping a branch that had already been unequipped.
  Local logs and captures are under `build/m25-action-sync/paused-pickup-transfer-30/`.

## Native peer drops

- Windows UCRT64 built the app and regenerated and linked the BOTW 1.9.0 game
  library. The game-site, layout, UI-text, multiplayer core, animation selector,
  direct invite, and WebRTC loopback checks passed.
- Two protocol 17 peers used scratch saves on the Great Plateau, a 30 FPS cap,
  960×540 output at 50% render scale, a 1400 MiB VRAM budget, and Vulkan heap copy
  and GPU overlap off. Both ran on the NVIDIA RTX 4050 Laptop GPU with driver
  610.88 and measured about 16–17 FPS after warm-up.
- The client threw a Tree Branch. The host saw the stock name and Take prompt,
  received one branch with 400 durability units, and saw the native weapon
  notification and tutorial. The host then held and dropped an Apple. The
  client's held view used the passive actor. Upon release the client used the
  Apple actor's native Take prompt and gained one Apple. The source items
  disappeared, and an extra A press left each collector's pouch unchanged.
- The test used the built-in controls for movement and input and a local
  clipboard fixture for pairing. The final build repeated the thrown branch
  and held-and-dropped Apple transfers and added an inventory-dropped branch
  in the reverse direction. Both branches preserved 400 durability units.
  Each item used the stock prompt, went into the pouch once, and stayed gone
  after an extra A press and playback of the buffered snapshots.
- Logs and captures are under the ignored
  `build/m25-action-sync/native-item-fresh-30/` and
  `build/m25-action-sync/native-item-final-30/` directories. Bow, shield,
  full-pouch, and nonzero-modifier replays remain open for protocol 17.

### First discovery on a peer drop

- The original build reproduced the missing card on a transferred Apple. The
  receiver showed `???`, started the native discovery event, and added the
  Apple through the late pickup replay. A local Hylian Shroom on the same
  client showed the stock card.
- Windows UCRT64 regenerated and linked the BOTW 1.9.0 library and rebuilt
  the app. The game-site, layout, multiplayer core, animation selector, direct
  invite, and WebRTC loopback checks passed.
- Two protocol 18 peers replayed the fix on scratch saves on the Great Plateau
  at a 30 FPS cap. Both used the NVIDIA RTX 4050 Laptop GPU with driver
  610.88, 960×540 output, 50% render scale, a 1400 MiB VRAM budget, and
  Vulkan heap copy and GPU overlap off.
- The client saw the stock Apple card and received one Apple. Taking a second
  Apple increased the count to two and showed the corner notification. The
  first Tree Branch also showed its card, entered the empty weapon pouch once
  with 400 durability units, and auto-equipped a live weapon actor. The
  client threw it back without toggling equip, and the host recovered one
  branch with 400 durability units. A second run used the inventory's Drop
  action on the newly auto-equipped branch. It appeared as a world actor on
  the host and was recoverable with the same durability.
- A separate replay used the same build, hardware, and settings and captured
  the receiver's game audio at 48 kHz. Both first-time peer pickups played
  the discovery jingle. Their fanfare waveforms matched the first pickup of
  a local Hylian Shroom, with normalized correlations from 0.978 to 0.998
  across successive 200 ms windows. The second Apple played the short pickup
  sound with its corner notification.
- Logs and captures are under the ignored
  `build/m25-action-sync/native-item-discovery-fixed-30/`,
  `build/m25-action-sync/native-item-discovery-inventory-30/`, and
  `build/m25-action-sync/native-item-discovery-audio-30/` directories.

## Thrown weapon pickups

- The Windows UCRT64 app and BOTW 1.9.0 library built with the native projectile-flag site.
  The game-site, layout, multiplayer core, animation selector, direct invite, and WebRTC
  loopback checks passed.
- Two local protocol 14 peers on the Great Plateau used scratch saves, 960×540 output at
  50% render scale, a 1400 MiB VRAM budget, and Vulkan heap copy off. Both used the
  NVIDIA RTX 4050 Laptop GPU with driver 610.88.
- At 30 FPS, the client threw a Tree Branch and a Boomerang. The host observed both in flight
  with the collectible flag clear. Each became collectible once settled. The host picked
  both up using A, and an extra press left the branch count unchanged.
- With both peers capped at 60 FPS and measuring about 47–49 FPS before the throw, the
  host threw a Soldier's Spear. The client observed the flight and landing, collected
  one spear, and saw its source snapshot entry disappear. An extra press left one spear
  in the pouch. A successful native boomerang catch was outside this replay.
- Logs and screenshots are in the ignored `build/m25-action-sync/equipment-thrown-live-30/` run.

## Dropped equipment pickups

- Windows UCRT64 rebuilt the app and the BOTW 1.9.0 game library. The game-site and layout
  tests and the multiplayer core, animation selector, direct invite, and WebRTC loopback
  tests passed. The core test checks routing and wire validation of equipment grants.
- Two local protocol 14 peers on the Great Plateau used scratch saves, a 30 FPS cap,
  960×540 output at 50% render scale, a 1400 MiB VRAM budget, and Vulkan heap copy off.
  Both ran on the NVIDIA RTX 4050 Laptop GPU with driver 610.88. The fixture scripted
  lobby setup, movement into pickup range, and controller input.
- Native inventory drops transferred a Wooden Shield, Traveler's Bow, and Woodcutter's Axe
  from host to client, and a Tree Branch from client to host. The axe had 1900 of its base
  4700 durability units and an Attack Up +5 modifier set in the host's scratch pouch.
  The full weapon pouch blocked the axe claim. Once the branch transferred out of the
  client's pouch, the axe came across with both values intact. An extra A press left one
  axe in the client's pouch. The host's snapshot stopped advertising the axe.
- A dropped apple still transferred to the client and increased its material count by one.
- In a second run with the final build, the host dropped an equipped branch and the client
  picked it up once. A separate branch thrown by the client replicated in the host's world
  with its collectible flag clear.
- Screenshots and logs are in the ignored `build/m25-action-sync/equipment-live-30/` and
  `build/m25-action-sync/equipment-final-30/` runs.

## Minimap markers and dropped-material pickups

- The Windows UCRT64 app and multiplayer core, animation selector, direct invite, and WebRTC loopback
  tests passed. The mock lobby exercised a routed pickup and grant, an impersonated collector, and rejection
  of a held item.
- Two local Windows peers on BOTW 1.9.0 and protocol 13 used scratch saves and settings on the Great Plateau.
  Both used an NVIDIA RTX 4050 Laptop GPU with driver 610.88, a 30 FPS cap, 960×540 output at 50% render
  scale, a 1400 MiB VRAM budget, and Vulkan heap copy off. The client showed the host's colored marker on
  the normal minimap while about 40 metres away horizontally. The marker was absent in inventory.
- The host released two apples through the native Hold and Drop actions. The client entered pickup range
  and used A twice. Both replica poses disappeared and the client's pouch went from zero apples to two.
  An extra press left the count at two. The client then dropped one apple and the host picked it up, leaving
  two apples on the host and one on the client. Screenshots and logs are in the ignored
  `build/m25-action-sync/environment-smooth-32/` scratch run.

## M2.5 held materials and item releases

- Windows UCRT64 rebuilt the app and regenerated and linked the BOTW
  1.9.0 x86-64-v3 gamelib `e5c3dd1133f2953b`. The multiplayer core,
  animation selector, direct invite, and WebRTC loopback tests passed.
  The site and layout suites passed 52 and 59 checks respectively.
  The three changed runtime sources cross-compiled for Linux x86-64.
- Two Windows Vulkan games near Oman Au Shrine ran at a 30 FPS cap with
  copied saves, 960×540 output, 50% render scale, 1400 MiB VRAM budget,
  and Vulkan heap copy and GPU overlap off. The host used an RTX 4050
  Laptop GPU (610.88) and the client used AMD Radeon Graphics (25.10.30.02).
- The 30 FPS run in `build/m25-items-live-r_pso4w6/` verified two and five
  held materials, with apples and Stamella Shrooms retaining separate
  identities while walking and after near and far releases. It also
  verified an inventory Woodcutter's Axe drop, spear flight and landing,
  one-handed Boomerang flight, put-away, and item teardown on peer leave.
  The receiver screenshots `five-front.png`, `five-walk.png`, and
  `five-far-drop.png` show the five-item sequence.
- The matching build in `build/m25-items-60-rxkx7p_3/` verified an
  equipped Boomerang drop from the client. The host replaced the held
  gear model with a world item that fell and rolled down the slope.
  `build/m25-items-fps60-lyzvhaoq/` repeated the five-item carry, walk,
  far release, Woodcutter's Axe drop, and spear flight at a 60 FPS cap.
  Both games reached approximately 60 FPS after shader warm-up.

## M2.5 grounded weapon throws

- The Windows UCRT64 app linked. The multiplayer core, animation selector,
  direct invite, and WebRTC loopback tests passed. Both changed runtime
  sources also cross-compiled for Linux x86-64. The installed-resource
  check resolved all 122 proxy actions, including the 11 new throw and
  catch actions, to native skeletal clips.
- Two Windows Vulkan games near Oman Au Shrine used BOTW 1.9.0, gamelib
  `baf44255c0bc3428`, and protocol 9 with source ID
  `9b8604dd9e1a33d4ef8ece71c57ea8f8fa1ead5f`. Both used copied saves,
  960×540, 50% render scale, a 1400 MiB VRAM budget, and Vulkan heap copy
  and GPU overlap off. The host used an RTX 4050 Laptop GPU (610.88),
  and the client used AMD Radeon Graphics (25.10.30.02).
- At 30 FPS, `build/m25-throw-live-hyfz_cb2/` verified wind-up, aim and
  release for `Weapon_Spear_002` and the one-handed Boomerang
  (`Weapon_Sword_051`). The receiver removed each held visual after
  release and restored the Boomerang on its catch animation. Each throw
  kept the same remote Link actor.
- At the 60 FPS cap, `build/m25-throw-live-3ant3f54/` repeated the
  checks for the Giant Boomerang (`Weapon_Lsword_051`) and Traveler's
  Sword (`Weapon_Sword_001`). Both games ran near 60 FPS and the
  Giant Boomerang reappeared after the two-handed catch state started.
- With 90 and 120 FPS caps, `build/m25-throw-live-eycsmh75/` verified
  `Weapon_Lsword_002` and the Sea-Breeze Boomerang (`Weapon_Sword_059`),
  including the catch and held-model restoration. During the test the
  host measured about 55–85 FPS and the client about 62–87 FPS.
- To repeat the test, run the ignored `build/m25-throw-build/build_fixture.py`
  and `verify_live.py range`. Native Linux gameplay and remote projectile
  flight remain open.

## M2.5 installed weapon catalog

- Windows built successfully, and the multiplayer core, direct invite, and
  WebRTC loopback targets passed. The equipment codec checks big-endian IDs,
  wrong-slot families, invalid IDs, and rejection of the shorter protocol 7 record.
  The changed equipment sources also cross-compiled for Linux x86-64.
- The BOTW 1.9.0 installed-resource check built 54 one-handed weapons,
  41 two-handed weapons, 39 spears, 33 shields, and 27 bows. All 194 aliases
  reused the native model lists, and all 27 bows kept their own AS files.
  The check preserved every stock ActorInfo record and verified the melee
  draw, ready, first attack, and stow selectors for all 134 melee identities.
  Paraglider and all six nocked-arrow aliases also passed resource checks.
  The ignored check is `build/m25-gear-catalog-build/verify_resources.py`.
- Two Windows Vulkan games on the Plateau near Oman Au Shrine used BOTW
  1.9.0, gamelib `baf44255c0bc3428`, and protocol 8 with source ID
  `b1dd205f140bb3c7cdb27252f9e33631f1cf8729`. Both used copied saves,
  960x540, 50% render scale, a 1400 MiB VRAM budget, and Vulkan heap copy
  off. The host used an RTX 4050 Laptop GPU (610.88) and the client AMD
  Radeon Graphics (25.10.30.02).
- `build/m25-gear-catalog-live-qnf3ziby/` shows the new sword draw, ready,
  swing, and stow at 30 FPS, and the spear draw and thrust at a 60 FPS
  cap. The same replay verified Hylian Shield guard, bow aiming with an
  ordinary nocked arrow, bowstring draw, and release for the native
  `Weapon_Bow_023` animation list.
- `build/m25-gear-catalog-live-xumidlk9/` captures `Weapon_Lsword_002`
  and the shared-model `Weapon_Spear_049` on the receiving games. Both
  played draw, ready, and first attack and returned to stowed. At the
  90 and 120 FPS caps, the two games measured about 82/81 and 78/79 FPS,
  respectively. Some native stows went straight to Wait, with the
  receiving controller returning to Idle.
- The 30 FPS replay in `build/m25-gear-catalog-live-o0afdtsb/` verified
  guarding and the bow body and bowstring draw, aim, and release for both
  custom-list bows. The verification required the ordinary nocked arrow
  on `Weapon_Bow_023`. The trace for `Weapon_Bow_072` shows a brief
  SpearDraw before BowDraw while a spear was equipped.
- Leave and same-slot rejoin retired and restored the three equipped models
  on both peers in the melee and bow replays. Rebuild the local
  `build/m25-gear-catalog-build/build_fixture.py` and run `verify_live.py range`
  to repeat the replays. Native Linux gameplay and weapon-specific effects
  remain open.

## M2.5 weapon families

- Two Windows Vulkan games in Tah Muhl Shrine (Dungeon000) used BOTW 1.9.0,
  gamelib `13365c313591b27e`, and source ID `d8f1cbe57e11d234264704b43eeae942dceb6140`.
  Both used scratch saves and settings, 960x540, 50% render scale, a 1400 MiB VRAM budget
  and Vulkan heap copy off. The host used an RTX 4050 Laptop GPU (610.88) and the client
  used AMD Radeon Graphics (25.10.30.02). The native observation is in
  `build/m25-weapons-jtk2dnpd/`. The receiving-game traces and captures are in
  `build/m25-weapon-live-pcclk2vu/`.
- At 30 FPS, native inventory swaps from axe to sword, spear and claymore retired only
  the prior weapon on the same remote Link. The receiver selected draw, drawn idle,
  stow, each normal chain hit, charge preparation, charged release and recovery to
  drawn idle for all three families. Spear charge also reached its final thrust.
  The drawn weapons are visible in the client captures. Draw and ready passed at
  60 FPS for sword, 90 FPS for spear and 120 FPS for claymore. Both games reached
  each measured target. Leave retired the weapon and same-slot rejoin restored it.
- The Windows app linked. Core, direct invite and WebRTC loopback tests passed. The
  local resource check verified the three passive packs, preserved stock ActorInfo
  records and found all 70 proxy clips in the installed animation archive. Linux
  gameplay validation is deferred to the owner.

## M2.5 passive axe and animation

- Windows UCRT64 runtime objects and app linked. Multiplayer core, eight-peer WebRTC loopback, and
  eight-peer direct invite tests passed. The mock lobby checked forged equipment ownership, revised
  identity and pose relay, late join, unequip, and equipment cleanup on slot reuse. The changed C
  sources cross-compiled for Linux x86-64. A local resource check verified both alias configurations
  preserve the stock actor records, the axe uses the passive profile and dummy physics, and the Link pack
  contains all ten animation entries.
- Two Windows games used BOTW 1.9.0, gamelib `13365c313591b27e`, and direct WebRTC loopback in Tah Muhl
  Shrine. Settings were 960×540 at 50% render scale, 1400 MiB VRAM budget, Vulkan heap copy off, and
  30 FPS target and measured. The host ran on the NVIDIA RTX 4050 Laptop GPU (610.88) and the client
  on AMD Radeon Graphics (25.10.30.02). Both games used scratch saves and settings.
- The client saw the host's axe move from about 1.43 m stowed to 0.87 m drawn on revision 1.
  Client captures show both placements with the client's own axe still stowed. The passive axe
  capture had no Take prompt. The remote animation controller reported AxeDraw, AxeSwing, AxeFinish,
  AxeSpin, Jump and Land. This checks the selected states. Exact clip timing and drawn idle pose remain open.
- The host used the native inventory to remove and equip the axe. The client capture shows the remote
  axe gone with the remote Link and the client's own axe still present. Re-equip restored the remote
  visual on revision 3. A native shrine exit retired both remote axes. Re-entry restored both in the
  same lobby. Client Leave and same-slot rejoin retired and restored both visuals again.
- Scratch evidence is in `build/m25-revision-wire-eqcu56sr/`, with client captures in `client/build/`
  and the controller and lifecycle traces in each `run.log`. Linux gameplay, a second rigid slot, and
  skinned equipment remain open.

## M2.5 equipment probe

Two Windows scratch games in Tah Muhl Shrine used BOTW 1.9.0, gamelib `13365c313591b27e`, direct
WebRTC loopback, 30 FPS target, 960x540, 50% render scale, 1400 MiB VRAM and Vulkan heap copy off.
The GPUs and drivers match the environment test. Both native stock axe actors activated and both
renderers applied equipment transforms from the other game. Only the host drew their axe and only
the client's remote visual moved from the stowed to drawn placement. The client still showed its
own axe stowed. The stock actor exposed Take, and the fixture does not cover equip changes or actor
retirement. See the [equipment handoff](../handoff/equipment.md#m25-equipment-probe) for scripts and evidence.
