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
