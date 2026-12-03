# PvP and fired arrows


## PvP and arrow sync, first stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0 + DLC, RTX 4050 Laptop, 30 FPS cap, two local peers at 50%
  render scale. Gamelib `c2b91839676cfd89` (no site change), protocol 29. Synthetic saves from
  `tools/mksave_gear.py`: `save_pvp` (Traveler's Sword, Bow and Shield, every arrow, three Lv2 rods), and
  `save_pvp_fire`/`_ice`/`_shock`/`_bombarrow` (that arrow equipped) and `save_pvp_firerod`/`_icerod`/`_thunderrod`.
  The client had 3 hearts (12 quarters). The attacker ran with god mode in most runs.
- Research (one peer, `k1`…`k4`, gdb on `f_7000cc4fbc`/`f_7000b8a64c`, fixture `fx pdmg`): the damage path above,
  the reaction sweep, and `ExpandFireField`/`IceField`/`ElectricField` spawned on Link (burn, freeze, shock).
  Spawned arrows and rod bullets do nothing until launched. The flying arrow is the nocked actor (`bow + 0x88`).
- Checked (`build/m28-bombs/pvp2`…`pvp14`, `k6`…`k8`):
  - Swing, host on client (`pvp2`): 12 → 7. A second hit 0.7 s later logged "(not taken)", the native
    invincibility. Client on host (`pvp12`): 12 → 7, through the host's own apply path.
  - Normal Arrow (`k6`): "arrow hit peer 1 for 5", the client took it, and its alias appeared.
  - Fire, Ice and Shock Arrows (`pvp5_*`): the client burned (and died at 3 hearts), froze (12 → 5) and was shocked
    (12 → 1). The host saw its proxy burn and the shock glow. Ice on the proxy shows since `pvp13`.
  - Bomb Arrow (`pvp6_bombarrow`): `Explode` at the hit point killed the client. Fire, Ice and Lightning Rods
    (`pvp6_firerod`, `pvp14_*`): the bullets were Link's and hit, and each element played.
  - Remote Bomb with PvP on (`k6`): the client's `Explode` killed it, as before.
  - PvP off (`k7`, `pvp7`): swings, fire arrows into the client and a cube bomb beside it left its 12. The bomb
    logged "(no player damage)", and the arrows and the burst still showed on the client.
  - Landed arrow (`k8`, memory read): the client's alias sat at the host's landed arrow (-1039.05, 250.93,
    1809.79). After the host picked it up, the alias was gone.
  - `test-multiplayer` (new `pvp_test`: codec, channel, routing, a forged attacker, PvP off on the host, a client's
    PvP flag not taken), `-animations`, `-direct` and `-webrtc`, `i18n_check.py` (0 missing) and
    `git diff --check`.
- Not checked: three peers in game (the routing test covers the host passing a hit on), Windows, 60 FPS, packet
  loss, the paused-target queue, and a Fire Arrow on a moving enemy (the owner's burst then comes when the actor
  goes).
- Harness (ignored, local, `build/m28-bombs/`):
  - `pvp_duo.py`: steps `face:<m>[:<side>]`, `swing[:n]`/`cswing`, `shoot[:hold]`/`cshoot`, `bomb`, `hp` (both
    peers' life from `mp status`), `shot:`, `s:`, `h:`/`c:`/`b:`. Env `PVP=1`, `HOST_SAVE`, `CLIENT_SAVE`,
    `SHOTS=n` (screenshots after a shot), `INI_HOST`.
  - `keep.py` (`N=1|2`) keeps peers running until `RUN/stop` exists. `c.py <port> <cmd...>` sends one command.
    `mem.py` reads `/proc/<pid>/mem` (actor walk, positions), and `aimshoot.py` logs arrow positions through a shot.
  - Fixture: `mp pvp 0|1` sets the PvP option live, `mp status` now has `health0..2` and `pvp`, and
    `fx pdmg <mode> <x1..x7> <stack0> <stack1> <0x8c bits> [frames]` calls Link's damage add (mode 0) or
    `0x7000b8a64c` (mode 1).
  - The Plateau's Old Man cutscene starts near (-1052, 1828). Stay near the spawn.


## PvP second stage

- Setup (2026-12-02): the same machine and harness as the first stage (Linux, Fedora 45, BOTW 1.9.0 + DLC,
  RTX 4050 Laptop). 30 FPS cap, two local peers. Gamelib `c2b91839676cfd89`, protocol 30. The client had 3 hearts
  (12 quarters).
- Saves (`build/m28-bombs/tools/mksave_gear.py`):
  - `save_pvp_flame`, `_frost` and `_thunder`: Weapon_Sword_033, 034 or 035 equipped.
  - `save_pvp_armor`: Armor_001 head, upper and lower, 9 defense.
  - `save_pvp_splash`: Bomb and Fire Arrows and a Fire Rod.
- Research (no game run):
  - ActorInfo shows the elemental weapon variants and `armorDefenceAddLevel`.
  - The ELink keys come from `ELink2/ELink2DB.sbelnk` in `Bootup.pack`. The user hash table starts at 0x60 (crc32 of
    the user name), and the u64 offsets follow it. The name table starts at header +0x58. A user's keys are the
    name-table strings whose crc32 appears in its block.
- Checked:
  - Flameblade (`pvp21_flame`): `ExpandFireField` on the client, then "swing hit Link for 24 fire", 12 → 0.
  - Frostblade on the armored client (`pvp37_frost`): `ExpandIceField`, then "for 11 (20, defense 9) ice", 12 → 0.
  - Armor (`pvp25_armor`): "for 1 (5, defense 9)", 12 → 11. The second swing inside the invincibility logged
    "(not taken)".
  - Hit stop (`pvp25_armor`, `FPLOG=1`): ratio 0.050 for three 33 ms frames after the hit, owed 0.00 ms, interval 2
    throughout. Normal steps came back on the next frame.
  - Spark (`pvp22`–`pvp24`, `SPARK=1`):
    - `GuardJustHit` whited out the attacker's screen, so it was dropped.
    - `Chemical_Spark` throws orange sparks from the hit point, but its flare draws as a dark star of rays.
  - Splash (`shootoff`):
    - `pvp30_bomb`: the client was 3.0 m from a Bomb Arrow's ground burst. Its game logged `Explode` at the burst
      point, 12 → 1.
    - `pvp31_far`: at 5.6 m no splash was sent, and the client kept 12.
    - `pvp27_fire`: a Fire Arrow played `ExpandFireField` at the client.
    - `pvp26`, `pvp28` and `pvp29`: through a harness bug, `shootoff` ran as a plain `shoot`. In each, a Bomb Arrow
      burst 2.1 m above the client's feet without a direct hit and was caught as a splash.
  - Rods (`pvp32_firerod`, `pvp35_wizz`): Link's Fire Rod bullets were claimed within 0.8 m of the hand and hit the
    client.
  - `pvp36_wizz`: a Fire Wizzrobe was spawned 5.7 m away (`fx spawn Enemy_Wizzrobe_Fire`) and watched for 40 s. With
    a temporary log of every rod bullet within 20 m, only Link's own appeared, so the rejection path didn't run.
  - `test-multiplayer` (splash codec and validation), `-animations` (`swmp_blade_element`), `-direct` and `-webrtc`,
    `i18n_check.py` (unchanged) and `git diff --check`.
- Not checked:
  - The Thunderblade.
  - Ice and Shock Arrow splashes, and rod-bullet splashes.
  - A Wizzrobe's bullet.
  - Three peers, Windows, 60 FPS (the hit stop is real time, so its length doesn't depend on the frame rate) and
    packet loss.


## PvP follow-up

- Same setup as the second stage (protocol 30, 30 FPS, client at 3 hearts).
- `pvp40` (Ice Arrow, before the fix): the arrow burst at y 252.6, 1.6 m above the client's feet and 0.6 m out.
  Only the splash went out, and its `ExpandIceField` took the client from 12 to 10. `pvp41` (after the fix): "arrow
  hit peer 1 for 5 ice" plus `Frozen` on the remote Link, and the client went 12 → 5.
  - In the screenshots, the client sees its own white frozen body. The host sees glints on the remote Link.
- `pvp42` (Thunderblade): `ExpandElectricField`, 12 → 1. The 22 damage that followed logged "(not taken)".
- `pvp43`/`pvp44` (Ice and Shock Arrows, `shootoff:2.5`, burst 3.2 m away) and `pvp45` (`shootoff:1.2`, 2.6 m): the
  splash was sent and the client played the burst, but the client stayed at 12. These bursts reach less than 2.6 m.
- `pvp46`: Fire Rod drawn for 60 s (`rod scan 1, in hand 1` every 5 s, from a temporary log) and a Fire Wizzrobe
  spawned 11 m away. The only rod bullets in range were Link's own, so the Wizzrobe never cast.
- The four multiplayer test targets pass.


## PvP follow-up 2

- Same setup (Linux, protocol 30, client at 3 hearts). 30 FPS unless noted.
- `spark1` (one peer, `fx place`, 3 m in front of Link): `Chemical_Spark`'s sparks rise high above the point.
  `Chemical_Flint` bursts at the point. Neither drew a dark star.
- Dark star:
  - `pvp51`: the spark was off (a temporary switch) and the scale was 0.05. The star appeared on the plume in the
    frame after the hit.
  - `pvp52` (0.3) and `pvp53` (0.15): clean.
  - `pvp54` (0.2, 100 ms, Flint): clean, sparks on the remote Link. Ratio 0.241–0.246 for three frames, owed 0.
- `pvp47`: both peers were moved to (-1684, 233, 1388) by the placed Fire Wizzrobe in D-6 (`EquipItem1`
  `Weapon_Sword_060`). The host was in god mode with a Fire Rod drawn, and a temporary log recorded every rod
  bullet.
  - Wizzrobe bullets appeared 14.9, 5.6, 4.0 and 2.8 m from the host's hand.
  - Two "came at Link" rejections.
  - One own bullet at 0.8 m hit the client.
- `pvp48`–`pvp50` (rod beside the client): the bullets flew past and burst about 60 m away, not expired, so the
  splash went to the real burst point. No player was near it.
- `pvp55` (`N=3`): the client's Flameblade (`cswing:2`) hit peers 0 and 2, both went 12 → 0, and the host and the
  third peer each showed `Chemical_Fire` on the other's remote Link.
- `pvp56` (60 FPS, armored client): "for 1 (5, defense 9)". Hit stop ratio 0.100–0.102 for four frames, interval 1.
  `pvp57` (60 FPS): Fire Arrow "arrow hit peer 1 for 5 fire", and the client went 12 → 0.
- The four multiplayer test targets pass.


## Arrow pickups and landed arrows

- `pick2` (apple) shows "Take" and is taken. `pick3` (`Obj_ArrowNormal_A_01`) and `pick4` (`NormalArrow`) show no
  prompt. `pick5` (`Obj_ArrowBundle_A_01`) is "Arrow x5", and setting its life to 1 (`pick6`) keeps it at x5.
- `pos1`: a spawned `Obj_ArrowNormal_A_01` rolled from -1041.4 to -1048.4 in 3.5 s, which is why it had no prompt.
- `arr2`: the client stood on the host's landed arrow, with no hit and 12 kept.
- `arr4`, `arr5` (`goarrow:1.2`): "Arrow / Take", "native Take completed for NormalArrow from peer 0", the "Arrow"
  notification, and on the host "peer 1 took local item 1".
