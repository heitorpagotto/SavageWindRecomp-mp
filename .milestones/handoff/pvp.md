# PvP and fired arrows


## PvP and arrow sync, first stage

- **Option.** "Players can damage each other (PvP)" on the multiplayer page (`multiplayer_pvp`, off by default,
  translated). The host's value decides: bit 1 of the first byte of every host position batch carries it
  (`STATE_PVP` in `mods/multiplayer/lobby.c`; bit 0 is still "environment follows"). Clients keep it in
  `SwmpLobby.pvp` and `SwmpM1Roster.pvp`. A client's batch must still start with 0.
- **Protocol 29.** `SWMP_MSG_PLAYER_HIT` (35, control channel, 18 bytes): attacker, target, element
  (`SwmpPvpElement`: none, fire, ice, shock, blast), source (`SwmpPvpSource`: swing, arrow, rod), damage in quarter
  hearts (at most `SWMP_PVP_DAMAGE_MAX`), and the hit position. A client sends its own hits to the host. The host
  drops any hit while its PvP is off, or whose attacker isn't the sender. It applies a hit on itself and sends each
  hit to every client except the attacker. Clients also drop hits while the host's last batch says PvP is off.
- **Detection (the attacker's game).** `update_pvp` (`runtime/multiplayer_presence.c`) runs after the remote Links
  are placed. Targets are the shown proxies, each a capsule from 0.25 to 1.55 m over its applied position, radius
  0.45 m. Each target is hit at most every 250 ms.
  - Swing: while the weapon's native trail plays (`weapon_blur`) and the weapon is in hand, the `Weapon_R` bone's
    path since the last update is tested with the reach added (1.1 m one-handed, 1.5 m two-handed, 2.0 m spear). A
    target more than reach + 1.2 m from Link is skipped. Each target is hit once per clip instance
    (`animation_activation`), so each swing of a combo can hit. Damage is the weapon's ActorInfo `attackPower`.
  - Arrow: the nocked arrow is `bow + 0x88`, and a shot launches that same actor. The arrow last seen on the string
    that gets 2 m from Link within 1 s was shot (`observe_fired_arrows`). It becomes a local item with `arrow` set.
    Each update its path is tested (0.1 m extra radius). When it vanishes, one more step at its last speed is tested,
    because an arrow that bursts or sticks between samples would otherwise miss. Damage is the bow's attack, plus
    50 for an Ancient Arrow. A Bomb Arrow's damage is its blast.
  - Rod: while one of the six magic rods (`swmp_magic_rod`: Sword 048–050, 060–062) is in hand, `each_actor` picks
    up `FireRodLv*`, `IceRodLv*` and `ThunderRodLv*` bullets that appear within 6 m of Link. Each is followed for up
    to 6 s, with the same last-step test (0.4 m extra radius). Damage is the rod's attack.
- **Application (the target's own game).** Hits wait in `pvp.pending` (at most 10 s) while the game is paused or in
  an event. A dead Link drops them.
  - Damage: Link's damage component is at actor `+0x840` (vtable `0x7001cd77d0`, actor at `+0x18`). Its add
    (vtable `+0x178` = `0x7000cc4fbc`, checked before the call) takes (kind, damage, two unknown fields, reaction,
    priority, flag). Called from the presence tick with (7, damage, 0, 0, 6, 2, 1), the same frame's damage
    handling (`0x7000cc4c3c`, vtable `+0x78`) takes the life, flashes Link red and plays the flinch. A lethal amount
    is the native death and Game Over. Reactions 2–17 flinch, 18 plays a Malice effect, and 21 voids Link out (avoid
    it). Priorities 3, 4 and 8 flash without the flinch.
  - Element: the burst an elemental Chuchu leaves, spawned at Link's chest: `ExpandFireField` burns,
    `ExpandIceField` freezes, `ExpandElectricField` shocks (with their own damage). A blast is `Explode` at the hit
    position. The burst comes first, and the weapon damage follows 1.5 s later: in the same frame, the damage's
    invincibility stopped the fire from catching. After a shock Link is often still invincible, and that damage
    logs "(not taken)".
  - Other peers, and the attacker itself, show the element on the target's proxy, which uses Link's ELink user
    `Player_GameRom`: `Chemical_Fire` and `ElectricShock` for 3 s, and the ice as a placed `Chemical_IceMagic`
    (`place_effect`, the bomb's matrix path without hiding the model). `Ice` and an unplaced `Chemical_IceMagic`
    showed nothing.
- **PvP off.** No detection runs and the host passes no hit on. Another player's Remote Bomb plays its sphere
  without the `Explode` bullet ("(no player damage)"). Enemies still take the blast: the owner reports its damage as
  before, and the host applies all of it, since its own copy took none.
- **Fired arrows (with or without PvP).** The six arrow `Bullet` actors are now in the gear catalog: aliases
  `SwmpGear<id>` with the arrow's own ELink user, and `attack` from ActorInfo for every model. The owner publishes a
  shot arrow in the item slots, never collectible.
  - Receivers show the passive alias following the owner's arrow through flight to where it lands. It is never the
    native actor, so it can't be picked up and hurts nothing. An Elemental or Ancient Arrow's alias emits `Shot`
    once.
  - When the owner's actor goes, it is gone for everyone (a pickup, or one stuck in an enemy). A Fire, Ice, Shock
    or Bomb Arrow is marked exploded where it comes to rest or vanishes. Receivers play `Chemical_Fire`,
    `Chemical_IceMagic`, `Chemical_Electricity` or `Chemical_Explosion` there through `play_burst`. On a short
    flight a new alias is requested at that point for the burst ("(on a new copy)").
  - Native arrows collide with the proxy's target capsule on the shooter's game: they stick or burst at the remote
    Link.
- **Not done:**
  - Splash: a Bomb Arrow, fire or rod burst near a player but not on them does nothing to them.
  - Elemental blades (Flameblade and the others) do plain damage; their actor names aren't mapped. Armor defense
    isn't applied (the add bypasses the per-kind modifiers at `0x700108c990`).
  - The attacker gets no hit stop or spark, and swing detection uses the hand path, not the blade.
  - A Wizzrobe's rod bullet that appears within 6 m of Link while he holds a rod counts as his.
  - Players can't pick up another player's landed arrow.
  [Verification](../testing/pvp.md#pvp-and-arrow-sync-first-stage)


## PvP second stage

Splash, elemental blades, armor, attacker feedback and rod ownership (protocol 30, no site change).

- **Splash** (`SWMP_PVP_SOURCE_SPLASH`). Validation requires an element and no damage. `send_pvp_splash` tests
  each shown remote Link outside `skip` against the burst point. It uses the body capsule with the reach added: 4 m
  for a blast, 3 m otherwise.
  - Arrows: `splash_arrow` runs just before `mark_exploded` for a bursting arrow. That's when it vanishes (two
    paths) or when it bursts at rest. It uses `item->hit_from` as the point, which is the last tested end, extrapolated
    one step for a vanished arrow. It skips `item->hit_peers`.
  - Rods: a bullet that goes before `pvp_rod_life_ns` splashes at its extrapolated end. One that only expires
    doesn't.
  - Target: `apply_pvp_element` places the burst at the hit position, 0.3 m up for fire, ice and shock, and nothing
    follows it. Other peers and the attacker don't show the element on the proxy.
- **Elemental blades.** `swmp_blade_element` (`runtime/multiplayer_assets.c`) maps variants 033, 034 and 035 of the
  Sword, Lsword and Spear families to fire, ice and shock. `test_swing_hits` sends that element.
- **Armor.** `swmp_armor_catalog` stores ActorInfo `armorDefenceAddLevel` with each native name. `armorNextRankName`
  chains the star levels as separate actors, for example Hylian Hood 3, 5, 8, 12, 20. `swmp_armor_defense` looks a
  name up, and `sample_armor` keeps `local_armor.defense[part]`.
  - `apply_pvp_damage` takes `max(damage - defense, 1)`. That's the defense rule the wikis describe; the native one
    wasn't traced, since `0x700108c990` is a listener dispatch, not a defense step.
  - Food defense and set bonuses are missing.
- **Feedback** (`send_pvp_hit`, not for a splash):
  - `show_pvp_spark` places `Chemical_Spark` at the hit point on the target's proxy (`place_effect`, model shown).
  - A swing calls `framepace_hit_stop(80 ms)` (`runtime/hle/framepace.c`). `rt_vfr_update` then multiplies the
    ratio by 0.05 while it runs, counts that time as given (`real = given`, nothing owed) and leaves the interval
    smoothing alone. A longer stop already running is kept, and it does nothing with `SAVAGEWIND_FRAMEPACE=0`.
  - Keys: `Player_GameRom`'s ELink keys include `Chemical_Spark`, `GuardJustHit`, `Frozen`, `ElectricShock`,
    `Chemical_Fire` and `Chemical_IceMagic`, but no `Hit` or `Damage`. The weapon users (`WeaponSmallSword`,
    `Weapon_Sword_033`, ...) only have chemical, blur and `ReactionEffect` keys.
- **Rod ownership.** `scan_rod_bullet` takes a `FireRodLv*`, `IceRodLv*` or `ThunderRodLv*` actor within 2.5 m of the
  `Weapon_R` bone and records Link's position. `test_rod_hits` confirms it on its first horizontal move away from
  that position. A bullet that hasn't moved yet waits. One that moves toward Link goes into `pvp.rejected` (8, a
  ring) and isn't taken again. One that disappears before moving is dropped.
- **Not done:**
  - Fire spreading through grass isn't shared.
  - A splash's `Explode` also hurts the target game's enemies.
  - The Wizzrobe rejection hasn't been seen in game.
  - The spark's flare draws dark.
  - Splash reach is a fixed radius around the attacker's view of the target. The native burst on the target's game
    decides the rest.
  [Verification](../testing/pvp.md#pvp-second-stage)


## PvP follow-up

- `test_arrow_hits` uses 0.4 m of extra reach for the step after an arrow vanished (0.1 m in flight). The proxy's
  own collider stopped arrows about 2 m above the feet and up to 0.6 m out, past the body capsule. Those were only
  caught as splashes.
- `show_pvp_element` for ice: the placed `Chemical_IceMagic` burst, then `Frozen` held in `pvp.shown` for
  `pvp_effect_ns`, the same way as fire and shock. Each shown element logs one line.
  [Verification](../testing/pvp.md#pvp-follow-up)


## PvP follow-up 2

- `HIT_STOP_SCALE` is 0.2 (`runtime/hle/framepace.c`) and `pvp_hit_stop_ns` is 100 ms. A near-zero step (0.05) drew
  Death Mountain's plume as a dark star. The comment there records the values tried.
- `show_pvp_spark` plays `Chemical_Flint`. `Player_GameRom` has it as one of the chemical keys.
- Rod ownership is unchanged and checked against a placed Wizzrobe. Its `FireRodLv1Fire` bullets come from its
  `EquipItem1` rod.
  [Verification](../testing/pvp.md#pvp-follow-up-2)


## Arrow pickups and landed arrows

- `test_arrow_hits` sets `LocalItem.landed` once an arrow moves less than `arrow_rest_m` (2 cm) in an update, and
  doesn't test it again. That also covers the vanished step when its owner picks it up.
- A landed Normal Arrow keeps `pose->collectible`, and `pickup_item` accepts `ITEMCAT_ARROW` for material-bit
  identities. On a receiver, a collectible arrow is native, and `arrow_pickup_actor` spawns `Obj_ArrowNormal_A_01`.
  It is placed at the owner's pose every update, since the single-arrow pickup rolls.
- In the claim, the owner accepts an arrow like a material: no durability. `finish_native_take` treats
  `ITEMCAT_ARROW` as non-equipment.
