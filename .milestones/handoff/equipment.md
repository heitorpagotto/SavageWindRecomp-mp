# Melee weapons and equipment groundwork


## Cryonis pillars

- **Native manager (1.9.0).** The Cryonis manager is a singleton (site `mp_icemaker_manager`, the
  pointer at `0x7001e0cd10`). It keeps its pillars as three actor indices at `+0x60`, `+0x70` and
  `+0x80`, with a pointer list (count `+0x38`, capacity `+0x3c`, entries `+0x40`). The next pillar is
  created ahead at `+0x170` while Cryonis is selected and the Slate is up. `0x7000b2e364(manager,
  position, normal)` places it, assigns an index and appends it. A cooldown is at `+0x140`. Its update
  (`0x7000b2d5f8`) drops entries whose index went invalid.
- **Breaking.** `0x7000b2e03c(manager, receiver, remove)` (site `mp_icemaker_break`) is Cryonis on a
  pillar. It sends message `0x08000004` to the pillar through the manager's messenger (`+0x90`), and
  with `remove` drops the matching entry from the list. The receiver argument comes from a resolved
  actor link through `0x7001070e58` (site `mp_link_receiver`). The pillar then plays its shatter and
  deletes itself. On land a pillar breaks itself within seconds.
- **Owner.** `observe_ice_blocks` resolves the three indices each sample. Listed, active
  `Obj_IceMakerBlock` actors become released, never collectible `LocalItem`s (`ice`). One the
  manager no longer lists, or whose actor is deleting, is marked `exploded` and repeats its last pose
  for 1 s, starting with the sample that marks it (`mark_exploded`). An empty slot in that sample made
  receivers delete their copy without the shatter.
- **Receivers.** `update_items` spawns the stock pillar upright at the owner's pose. Once the copy has
  shown, it is moved to the owner's pose only when its real position is more than 5 cm away
  (`ice_follow_m`), such as after a push by another rising pillar. A receiver's own copy of that
  pillar pushes too. Samples differ by about 2 cm, so the rise is left alone. On `exploded` they call the break with `remove` 0
  through their own manager, drop their handles without deleting (`forget_actor`) and mark the slot
  `broken`. A broken slot is not shown again while the owner still publishes that instance. A
  receiver's own manager does not list peers' pillars.
- **Peer breaks.** If a retained, shown pillar stops being active on a receiver, it broke there. The
  slot becomes `broken`, and `sample_ice_claims` publishes a claim for 1 s: owner instance,
  `carried_for` = owner + 1, `released` and `exploded`, at `placed_pos`. `follow_ice_claims` on the
  owner breaks the matching pillar with `remove` 1. Its next sample publishes the break to everyone.
- **Breaks seen.** Cryonis on a pillar, a fourth pillar, blasts, and a pillar raised against another.
  Sword hits do not break pillars natively. A copy already breaking from the same blast when the
  owner's break arrives is only let go (`forget_actor`), so its shatter finishes. Every other removal
  of a peer's pillar copy logs its reason, including a copy that never became active.
- **Protocol 24.** `carried_for` may now go with `exploded` (a pillar break claim). Bomb claims never
  set it. `Obj_IceMakerBlock` is in the item catalog by name, which adds one item alias (306).
  [Verification](../testing/equipment.md#cryonis-pillars)

## Remote Bomb rune

- **Native states (1.9.0).** L with a bomb rune selected plays `ItemBombReady` in the upper slot over
  `Wait`/`Move`. The bomb then sits at `player + 0x88` while the upper slot plays `GrabWait`. The base
  plays `GrabThrow` for R and `GrabPut`, then `GrabStand`, for A. A second L plays `ItemBombStart` in
  both slots. About 80 ms later the bomb hides its model (`actor + 0x518` bit `0x20`), and the game
  deletes it about 0.7 s later. The actors are `RemoteBomb`, `RemoteBombCube`, and the `…2` upgrades.
  The selected rune is the s32 game-data flag `PlayerEquipItemType` (0 round, 1 cube). The rune
  manager's `+0x248` copies it every frame.
- **Sender.** `swmp_proxy_bomb_action` maps those states to `BOMB_READY`, `BOMB/CUBE_HOLD`, `_WALK`,
  `_RUN` (split by speed like the raised Slate), `_THROW`, `_PUT`, and detonation to the existing
  `RUNE_CAST` clip. The shape is kept through the throw and put after the actor leaves the hand.
  `SWMP_RUNE_BOMB` shows the Slate during creation and detonation. Link's own held bomb is observed
  as an item (`sample_items`). It stays tracked after release. When it hides or dies within 2 s of
  `ItemBombStart`, the item keeps its last world pose for 1 s with the new `exploded` bit.
- **Proxy clips.** The carry states layer `Lift_Up_Bomb`/`Lift_Up_BombCube` over the gait with the
  `Lift` mask. Like the native `GrabWait`, the layer has `Extend/FrameCtrl/FrameCtrl0 {StartFrame 30}`,
  which holds the lifted pose. Without it the 13-frame lift looped and the arms dropped. Throw and
  put use `Lift_Throw_Bomb*`/`Lift_Put_Bomb*`. The pack is now 268 files (271 with interaction). The
  earlier 206-file note no longer limits it (the SFAT count is 16-bit).
- **Receiver.** A bomb its owner holds uses the passive alias. A released bomb is the stock
  `RemoteBomb*` actor, so the local Link gets the native pick-up prompt. The local L does not
  detonate it. Stock bombs follow the owner's pose with `place_gear(..., reset_motion)`. The native
  matrix setter's fourth argument bit 0 also resets the physics body's motion. Without it, gravity
  accumulated between moves and a held bomb sank to the ground.
- **Carrying a peer's bomb.** When the local Link holds a peer's stock bomb, the slot is `carried`.
  The local game owns its pose and stops following the owner. The carrier publishes a claim item
  (owner instance, `carried_for` = owner peer + 1, `released` = not in hand) in a free item slot.
  Other peers do not display claims. The owner moves its real bomb to the claim pose
  (`follow_bomb_claims`) and reports it as held while the claim is held, so third peers use the
  alias. The carrier gives authority back only after the owner's snapshot shows it held for 1 s
  past the carrier's last hold. A carried peer bomb is never observed as the carrier's own item.
  Only the owner detonates. Its blast pose is where the carrier left the bomb.
- **Claim pose for third peers.** The owner's stock bomb ignores the follow moves while a peer holds
  it. Its physics body keeps its own position, and the owner's matrix write is overwritten before
  the next sample. `follow_bomb_claims` stores the held claim's position and rotation on the
  `LocalItem`. While the claim is held, `sample_items` publishes those instead of `actor + 0x398`.
  A blast during the carry is then at the carrier's hands.
- **Explosion on receivers.** A native detonation of a non-owned bomb was not found. Forcing the
  root AI (`actor + 0x558`, child 3 is the `BombExplode`/`Delete` sequence) enters for one frame and
  returns. The player detonates through a player-item message that the root validates against the
  owner link at `root + 0x140`. On the `exploded` bit, each receiver spawns the stock `Explode`
  bullet at the blast pose (native damage, knockback and a dust puff, about 2 hearts at 1 m, none
  at 5 m). The blast itself plays on a stock bomb (next item).
- **Native blast.** The blue sphere is `Chemical_Explosion` on the bomb's own ELink user: `Bomb` for
  `RemoteBomb`/`RemoteBombCube`. The Lv2 actors use `Bomb2`, which has the same assets (seen in
  game on Linux). It is
  a blend of `Chemical_Explosion_00`/`_01`, emitter sets `Test_Explosion`/`Test_Explosion_1` in the
  resident `Effect/GameResident.sesetlist`. Native BombExplode `enter` (vtable `0x7001bdb7d8`,
  1.9.0) sets `actor+0x518 |= 0x20`. A gdb trace of a native detonation then showed the chemical
  manager (`0x7001181550` → `0x7001587cb8` → `0x7001587e50`) calling the same `searchAndEmit`
  multiplayer uses. Right after, it calls `0x700159f8a8(handles, mtx34)`.
  - `0x700159f8a8` (site `mp_effect_matrix`, about 40 game callers) takes the 0x20-byte pair
    `{ELink event, id, SLink event, id}`. It writes the 3x4 matrix to `event+0xc0`, unit scale to
    `event+0xb4`, and sets `event+0x180 |= 8`. On the SLink event it writes the translation.
  - The asset parameter `Matrix` (asset parameter 9) is 0 for these assets (and for `Chemical_Fire`
    and other reactions). That mode takes the event's own matrix, not the user's root matrix.
    `BombAppear` uses 2 and follows the actor, which is why it showed and the reactions did not.
    Writing the matrix and scale without the `+0x180` flag still showed nothing.
  - `play_bomb_blast` emits, calls the site with an identity rotation at the blast point, and hides
    the model. The stock bomb is released 0.7 s later, close to the native deletion. A receiver
    that still showed the alias requests a stock bomb at the blast point and plays it when ready
    (`RemoteItem.blast`, `blast_pos`). An exploded slot keeps its actor until then unless the local
    world changes.
  - A bomb that explodes while the receiver's Link carries it takes the same path. The owner's
    blast pose is the claim pose at the carrier's hands. The `Explode` bullet knocks the carrier
    down, which makes Link drop the hidden bomb before it is released, and his own rune works again
    once he is up.
- **ELink data.** `ELink2/ELink2DB.sbelnk` (in `Pack/Bootup.pack`, XLNK version 30) keys users by
  the CRC32 of the user name: sorted u32 hashes at `0x60`, then u64 user offsets. Names are offsets
  into the name table (header `+0x58`). A user has a 0x30-byte call table after a u16 sort table.
  Each entry holds name offset, asset index, flags (bit 0 container), parent, and an asset param
  offset from the asset param table at `0x5040`. Asset params are a u64 mask, then one word per set
  bit (top byte 1 = string offset, 0 = direct value index). Parameter names are in the define table
  at `0x47e8`. Direct values follow the local property and enum name tables (u64 each) after
  `0x3c4b4`. `Explode` and `Player_GameRom` map `Chemical_Explosion` to `Explosion_Depth_1`, through
  switches on the global slow-motion and effect-load properties. Parsers are in
  `build/m28-bombs/tools/` (local, not committed).
- **Protocol 20.** Item flag byte: bit 0 collectible, bit 1 released, bit 2 exploded (requires
  released, not collectible), bits 3–6 `carried_for` (0–8, excludes collectible and exploded).
  `SWMP_RUNE_BOMB` was added. Older peers reject both.
  [Verification](../testing/equipment.md#remote-bomb-rune)

## Paused drop owners and repeat equipment pickups

- Presence continues to process incoming claims and publish world items in
  the inventory. Owner-side validation requires a live world, current item
  instance, and nearby collector. The collector waits until gameplay resumes
  before running the granted Take in their own game.
- Released materials can settle in an observer's world while the owner is
  paused. Inventory drops and weapons already at rest stay collectible. An
  airborne weapon still needs to settle on the owner.
- If native Take attaches the stock item actor to Link, multiplayer releases
  its references and lets Link keep that actor. When the corresponding slot
  is empty, native pouch selection marks the exact new entry equipped.
  First-discovery events retain control of their own equip step.
  [Verification](../testing/equipment.md#paused-drop-owners-and-repeat-equipment-pickups)

## Native peer drops

- Protocol 17 carries separate release and collectible bits for each item instance.
  Held items use the passive visual aliases. Supported released materials, weapons,
  bows, and shields use their stock actor packs. The receiver follows the owner’s
  airborne transform through landing, then leaves the actor to native physics.
- The game supplies the Take prompt and starts the pickup action. The native action
  hooks defer the pickup while the item owner validates the claim against their
  live actor. The receiver resumes the game’s action on the retained actor after
  the grant, with the original equipment durability and modifier restored. If the
  native Take state already retired the receiver's actor, the grant recreates it
  at the interaction point and resumes on that stock actor. Buffered poses for
  a collected instance cannot recreate it after the grant completes.
- The former multiplayer prompt and its A-button handler have been removed.
  [Verification](../testing/equipment.md#native-peer-drops)

### First discovery on a peer drop

- A first-time Take starts the native discovery event, which then calls the
  inventory pickup action. The previous hooks deferred that callback from
  inside an already running event and replayed it from the multiplayer tick.
  This added the item after the card and equip steps expected it.
- The discovery entry now queues the claim before the event starts. After the
  grant, the receiver restores the equipment data and starts the native event
  with the same argument. Multiplayer releases its references to the actor so
  the event can finish the pickup, any auto-equip, and cleanup itself.

## M2.5 held materials and item releases

- Sample the five world CarryBox indices in the material manager. Each
  instance keeps its model and interpolated world transform through
  carry, placement, and toss. The inventory preview uses its own actors.
- The remote Link and his armor use native material hold clips and blend
  them with walk or run playback. The native `GrabPut` state uses
  a 30-frame track for the far release.
- Normal inventory discard uses the completed native spawn request.
  Equipped discard and weapon throws track the released equipment
  actor. Registered aliases reuse installed model lists with passive
  actor behavior. Later checkpoints added [shared pickups](../testing/equipment.md#dropped-equipment-pickups).
- Protocol 10 carries up to 12 item instances per owner in pose snapshots.
  The receiver culls items by their own positions and retires them
  when the owner leaves or either side changes areas.
  [Test evidence](../testing/equipment.md#m25-held-materials-and-item-releases)

## M2.5 grounded weapon throws

- Sword, large-sword, and spear throws use their native wind-up, held aim,
  and release clips. Native `WeaponThrowCharge` uses a 36-frame aim track.
  The sender retains the starting melee family through `WeaponThrow`
  because the held actor detaches before the release finishes.
- One-handed and Giant Boomerangs catch in `WeaponThrowCatch` on layer 1,
  slot 1 over `WaitAttention`. The receiver selects the catch clip by
  melee family. Normal equipment revisions remove the held model at
  release and restore it on catch. Revisions and the snapshot format
  still use protocol 9.
- This covers Link and the held model during grounded throws. Projectile
  flight, impacts, and moving or airborne variants remain open.
  [Test evidence](../testing/equipment.md#m25-grounded-weapon-throws)

## M2.5 installed weapon catalog

- The previous build supported only four melee models, two shields, and two
  bows. The runtime now builds passive aliases from the installed ActorInfo and
  actor packs for the five numbered equipment families. It resolves aliases
  by the native family and variant number on each peer.
- Protocol 8 sends a 16-bit identity per equipped slot. Existing position
  snapshots still carry each item's relative transform and equipment revision.
  Both peers need the matching build.
- Melee variants reuse their one-handed, two-handed, or spear action map.
  Each item uses its own model list, and bows keep their native animation
  sets, including the two bows with custom lists. The three numbered actor
  records without models have no passive visual.
  [Verification](../testing/equipment.md#m25-installed-weapon-catalog)

## M2.5 weapon families

- Resume review confirmed that the previous checkpoint recognizes the Woodcutter's Axe
  as its only melee identity and gates the large-sword idle and draw clips on the axe's
  measured attachment height. The installed 1.9.0 data has the Sword, Spear, and Lsword
  `001` actor packs. The first weapon slice probes these three alongside the axe before
  widening the action map.
- Added stable identities and passive alias entries for Traveler's Sword, Traveler's Spear
  and Traveler's Claymore. The three share the existing weapon slot, revision and pose layout.
  The equipment codec test covers each identity and rejects it in the shield slot.
- Windows core, direct invite and WebRTC loopback targets passed. The local
  `build/m25_weapon_resources.py` check verified that all alias entries can coexist, stock
  ActorInfo records are preserved, the three new packs use the passive profile, and all
  70 proxy states reference installed clips.
- The proxy action map now separates one-handed sword, spear, and large-sword clips. The
  axe and claymore share the large-sword actions. The sword and spear have separate draw,
  ready, stow and attack-chain clips.
- The native Windows trace in `build/m25-weapons-jtk2dnpd/` captured all grounded chain
  steps and charged releases. The installed controller uses the same spear clip for hits
  two through four. The proxy gives each hit a distinct action so each can start playback.
  Charge preparation and release are separate actions for all three weapon families.
  The spear rests about 0.43 m above Link's root when stowed and 0.58–0.73 m when drawn.
  The sword and large weapons use a higher stowed attachment.
- The Windows app linked with source ID `d8f1cbe57e11d234264704b43eeae942dceb6140`
  and uses the existing 1.9.0 gamelib `13365c313591b27e`. The updated core test passed
  a simulated lobby weapon revision change with the shield and bow preserved. Direct invite
  and WebRTC loopback tests passed again.
- The receiving-game run in `build/m25-weapon-live-pcclk2vu/` confirmed native sword
  equip replaced the remote axe on the same Link. The client selected draw, ready, stow,
  all four normal attacks, charge and return to ready at 30 FPS. Draw and ready also
  passed at 60 FPS.
- The same run confirmed spear equip replaced the remote sword. All five thrusts,
  charged rush and finish, draw, ready and stow passed at 30 FPS. Draw and ready also
  passed at 90 FPS. A client capture shows the drawn spear on the remote Link.
- Claymore equip replaced the spear and reused the large-sword draw, ready, stow,
  normal chain and charged spin. The client selected every expected action at 30 FPS,
  and draw and ready passed at 120 FPS. The client capture shows the drawn claymore.
- Client Leave retired the claymore. A same-slot rejoin restored it from the current
  equipment record. All three weapon swaps preserved the original Link proxy. The launcher
  was `build/m25-build/Play-M25.cmd`. The scratch run used the ignored
  `build/m25_weapon_live.py` and `build/m25_verify_weapons.py` against that checkpoint. See the
  [test record](../testing/equipment.md#m25-weapon-families) for the full settings and evidence.

## M2.5 passive axe and animation

- The initial axe checks used the local 1.9.0 gamelib `13365c313591b27e` and source ID
  `76b08c288fd4ca87a334826f624e3a5b03ed711e`.
- The Woodcutter's Axe uses a passive local alias and its own actor index for each remote Link. A
  reliable equipment revision on the control channel gates the relative transform in 20 Hz snapshots.
  The native weapon getter only samples the local player. The host replays current records to newcomers
  after WELCOME and clears the record on departure before the slot can be reused.
- The proxy plays landing, axe draw, first swing, finishing swing and spin from installed clips. The native
  `Wait` state can cover both stowed and drawn idle. This first slice used generic idle for it, so the
  drawn axe can render beside a hand in a neutral pose. Find a native draw-state signal before adding a
  drawn idle animation. Clip phase and layered native blends are also open.
- The [test record](../testing/equipment.md#m25-passive-axe-and-animation) lists the native unequip, re-equip, travel,
  Leave and same-slot rejoin checks. The ignored `build/m25_revision_probe.py` builds the isolated clipboard
  and animation trace fixture. `build/m25_run_revision.py` drives the game over local control using scratch
  saves. At the inventory pause the runner reads `inventory-input` inside the new scratch directory.
  Each line starts with `host` or `client` followed by a control command, or `sleep` with seconds.

## M2.5 equipment probe

- The 1.9.0 `g_site.player_equipment` getter exposed the equipped Woodcutter's Axe in category 0 in both
  Windows games. The equipped actor's matrix at `+0x398` follows its placement. At the same idle
  position, the host's sampled height above Link changed from about 1.43 m stowed to 0.83 m drawn and
  its basis changed as well. The scope is a rigid weapon. Hair and armor still need a skinned-model path.
- A separate local actor created through the existing presence request, taken into an owned actor index
  and moved through the matrix setter rendered beside the remote Link. This was a stock weapon actor
  in scratch only. The drawn capture shows a Take prompt, so production needs a passive visual actor
  with its own indexed lifecycle.
- The ignored `build/m25_equipment_probe.py`, `build/m25_build_probe.py --equipment`, and
  `build/m25_run_equipment.py` build and run the scratch probe. It uses one known installed weapon
  and expresses its transform in Link's yaw frame. Its temporary encoding borrows unused position
  fields. Keep that experiment out of the production wire format. The local placement run is in
  `build/m25-equipment-md8xh7xs/`. The direct WebRTC run is in `build/m25-equipment-wire-e2yv1mv9/`.
  Only the host drew their axe. The client applied the remote change from 1.43 m to 0.83 m while
  its own axe stayed stowed. The client captures `build/equipment-stowed.png` and
  `build/equipment-drawn.png` show the pose change. The scratch actor also lacks per-slot cleanup.
- The probe informed the passive alias, independent actor index and separate identity and transform
  messages in the current slice.
