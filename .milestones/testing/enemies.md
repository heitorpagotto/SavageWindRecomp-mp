# Enemies

## Enemy poses

- Setup (2026-12-11): Linux, Fedora 45, RTX 4050 Laptop (driver 620.73.04), 30 FPS, fixture, god mode, `save_sword`, both
  peers on one machine. Gamelib `a94df85075823928`, protocol 37.
- `probe_rigs`: Bokoblin 75 bones, Lizalfos 67, Lynel 115, horse 47. Enemy weapons are one-bone actors (bows 10, the quiver 7).
- `f3` (blue Bokoblin; the client fights, the host watches from 11 m): the host's copy showed the client's flinches and
  staggers frame by frame, and stayed with the client's remote Link. Health matched (32, 27, ... 7).
- `f6` (before the hurt rule): the client's hits kept the Bokoblin flinching, it never noticed the client, and the host only
  got replayed reactions. `f7` (after): the host showed the client's pose from the first hit to the death.
- `f5`, `f8` (the host locks on and swings at a copy that shows the client's pose): `plays its own pose again (Link attacks
  it)`, then `hit here for 5`, and the copy showed the client's pose again afterwards.
- `f4`: death while shadowed: `plays its own pose again (dead)`, then the native death.
- `camp2`, `camp3` (four camp Bokoblins at noon, the client fights): all four copies on the host showed the client's poses.
  Swords, the shield, bows and a horn attached rigidly. Each drawn sword root was within 1.5 cm of its enemy's shown
  `Weapon_R`.
- `test-multiplayer` (pose table codec, relay), `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`, `git diff --check`.


## Enemy sync follow-up 5

- Setup (2026-12-08): as follow-up 4.
- `slide.py` (masked host 18 m from the fight, the client walks in circles): time the host's copies stood but moved faster than
  0.7 m/s, of the time they stood. The client's own enemies do this for 1 to 2 s as well (turns).

  | Run | Sliding | Median gap, enemies 1 to 3 |
  | --- | --- | --- |
  | `slide1` (before) | 5.8 of 108 s | 0.7, 1.0, 0.7 m |
  | `slide2` (standing rule; enemy 2 stuck) | 2.2 of 54 s | 1.8, 4.5, 1.1 m |
  | `slide3` | 2.4 of 105 s | 0.9, 0.6, 0.8 m |
  | `slide4` (stuck rule; enemy 1 at the masked host) | 1.1 of 112 s | 21.2, 0.6, 1.2 m |
  | `slide5`, `slide6` | 2.3 of 112 s, 3.6 of 114 s | 0.8 to 1.1 m |
  | `slide7`, `slide8`, `slide9` (final) | 2.0 of 116 s, 4.6 of 122 s, 3.0 of 114 s | 0.5 to 1.2 m |

- `ambush`: the traveler was gone on the host when the copy appeared. Hits, the death and the bananas as in `yiga1`.
- `hide`: the three archers at (-3748, 1412) matched by placement, with no spawn messages and no extra actors. No Yiga inside.
- `mob` (Moblin masks), `bmask`: no notices. `liz` (Lizalfos masks): the Lizalfos stayed in `Wait`; one other enemy noticed the host.
  `lynm` (Lynel masks): the host's Lynel fought after a while, and the client's followed.
- `mfight` (the client in Majora's Mask attacks): the silver Bokoblin fought back, and its health matched to the end.
- `trio5`, `mold6`, `leave2`, `lyn5`: as before. `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `git diff --check`. No crash.


## Enemy sync follow-up 4

- Setup (2026-12-08): as follow-up 3, protocol 35.
- `yiga1`: the client talked to the traveler at (-868, 1441). The Yiga attacked the client, and the host's copy appeared and
  fought the host. The host's 50 damage (forced) took the client's from 144 to 94, the client's kill (forced) ended both, and
  both had the bananas.
- `yigasolo`: the sickle was gone 1 to 2 s after the death, with no peer near as well.
- `range`: the host moved away from a camp the client fought. Copies 42 to 69 m from the host stopped in the middle of an
  animation and went on once the host was near again.
- `shock1`, `shock2` (Thunderblade): the first hit knocked the silver Bokoblin's bow away on both peers.
- `bmask` (host Bokoblin mask, client Majora's): before, two notices after 8 s set both camps on the players. After, no notice in
  45 s.
- Molduga: `mold3` (before) matched the hunts, then the copies went up to 130 m apart. `mold4` (no check that the owner's copy
  moves): the client's copy was held at the host's stopped one. `mold5` (final): ten lunges, 0.5 m apart or less, with the
  leader changing; 11 m apart or less while idle, in samples taken one after the other (one sample during a hunt was 24 m).
- `trio4`, `lyn4`: as before. `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `git diff --check`. No crash.


## Enemy sync follow-up 3

- Setup (2026-12-08): as follow-up 2, gamelib `22a8b4d5e72b9b6c`, protocol 35 from `trio2` on. The games ran at 60 FPS.
- `base1`, `base2` (before): in `base1` the client left the host's range and came back. The host's silver Bokoblin kept target
  5bb, which no longer existed, and played `Noise` and `NpcDefeatSearch` to the end. `stale1` (after): it noticed the new
  proxy and fought on.
- `leave2`: after the client went away the host's camp had no targets, and it noticed the host when it came close.
- `trio1` (before): both clients hit the silver Bokoblin, and its health was the same on all three. One client had two
  `Weapon_Shield_006`, 0.3 m apart. `trio2`, `trio3` (after): one of each weapon on every peer. The shared sword and shield
  lay at the same spot; the unshared bow lay up to 5 m apart.
- `delay1`, `delay2` (80 to 120 ms each way, 3% loss): hits, the disarm, the death and the drops arrived, and no copy was moved
  by a snap.
- `unb1`, `unb2` (blocked count held at zero): the same as `base1` and `base2`. `rock`: a played `GrabAndShoot` made no
  `Rock_Weapon`.
- `lyn3`, `fight3`: as before. `test-multiplayer` (the placed message), `-animations`, `-direct`, `-webrtc`, `git diff --check`.
  No crash.


## Enemy sync follow-up 2

- Setup (2026-12-08): as the follow-up below, two peers, 60 FPS, the player's mod overlay active. Gamelib
  `22a8b4d5e72b9b6c` for `stareM2`, `stareU2`, `fight2`, `night3`, `lyn2`, `hinox3`, `leave` and `leave2`, a tracer build for `fix1`
  and `fix2`, and `b9d9b31f62b6b888` before the fix.
- `trip` (before the fix): the host was in the Oman Au shrine while the client killed the four enemies of the camp outside.
  The host had all four kills while inside. After it left by the elevator its copies died, and at the camp `Demo040_0` (the
  chest unlocking) played. The client killed two at the bow camp during the host's fast travel to the Plateau tower, and
  the host's copies died when it arrived. The kills were forced (`edmg`); the shrine and the travel were real.
- `night1`, `night2`, `night3` (23:00, masked host): the camp slept on both. With the horn guard dead, the client's whistle woke
  its copies, and the host's played `SleepEnd` about 1.5 s later and fought.
- `fight1`, `fight2`: the client's sword knocked the silver Bokoblin's bow away. The host's dropped it too, and after the kill
  one bow lay at the same spot on both.
- `loss2` (10% of both peers' UDP packets dropped, 367 of 3600 on one): every hit, death and drop arrived, and health was the
  same on both.
- Flicker, `stare.py` (the client stands in the camp for about 50 s), host copies of enemies 1 and 2, `Search` states:

  | Run | Enemy 1 | Enemy 2 |
  | --- | --- | --- |
  | `stareM`, masked host, before | 101 | 25 (150 on the client) |
  | `stareM2`, masked host, sight hook only | 156 | 81 |
  | `fix1`, masked host, both fixes | under 3 | 5 |
  | `stareU2`, unmasked host, sight hook only | 12 | 41 |
  | `fix2`, unmasked host, both fixes | 9 | 29 (one spell at 29 m) |

- Mask: in `stareM` the masked host's enemy 2 was reported as noticed while it walked over. In `stareM2` it was not.
- `lyn2`, `hinox3`: the copies followed and fought as before. `leave2`: after the client went away, the guard and one Bokoblin
  noticed the host when it came close.
- `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`, `test_layout.py`, `git diff --check`. No crash.


## Enemy sync follow-up

- Setup (2026-12-08): Linux (Fedora 45), BOTW 1.9.0 + DLC, RTX 3070 Ti, protocol 34, 60 FPS, 50% render scale, god mode,
  hour 12, a copy of a late-game save. Gamelib `b9d9b31f62b6b888`; `7b99c179c62b4d9c` for the first `kills` run and
  `n1` to `n6`, `mask2`, `leave`, `talus1`.
- `kills` (three peers): the client killed two camp Bokoblins. The host's list survived a forced world change. On
  arrival its copies died, and it removed two swords, a shield and the horns. A third peer that joined later had both
  kills before it arrived, and its copies died too.
- `moon` (three peers): the host's Blood Moon cleared the list on all three, and all four enemies were back everywhere.
  In the second `kills` run `bloodmoon` did not start within 80 s while the host was being shot at.
- `kills` (first run) showed dozens of `noticed`/`alerted` pairs for one enemy on both peers. After the fix, `n2` had at
  most 7 per enemy in 40 s, with the host's copies on the client.
- `n5` (host in Majora's Mask): the host's lookout played `Doubt` and `Wait`, and no notice went out. `mask2`: an
  unmasked client arrived, and the masked host's copies fought the client.
- `leave`: after the client left, the host's lookout lost its battle bit and went idle.
- `talus1` (before): the host's Talus stayed asleep and only played attack clips. `talus2`: `GetUp`, `Turn`,
  `BattleWait`, throws and arm repairs on both, at the same spot.
- `hinox3`: the client's hits (3 x 38) reached the host, and the host's Hinox went `WakeUp`, `SleepEnd`, `Notice`,
  `BattleWait`.
- `disarm`: forced drops on either peer were replayed on the other, within 0.5 m. After a kill only that enemy's bow was
  shared; the first run also shared a living Bokoblin's sword and shield. `take`: the client took the knocked sword with
  A, and the host's went.
- `lyn`: the client's copy played the host's `RushAttackStart`, `Loop`, `End` and `AttackSwordNear1`. `mold`: `JumpAttack`
  at z 3216.7 (host) and 3216.4 (client). Frame stalls over 1 s dropped all matches once; they came back at 0 to 1 m.
- `test-multiplayer` (killed list, disarm and taken messages), `-animations`, `-direct`, `-webrtc`,
  `test_game_sites.py`, `test_layout.py`, `git diff --check`. No crash.
- Not checked: 30 FPS, Windows, packet loss, the slides by eye.


## Enemies matched by placement

- Linux, 30 FPS, god mode, gamelib `7b99c179c62b4d9c`, protocol 33, fixture build, three local peers.
- Probe (`keep.py N=1`, bow camp): the `Enemy_*` actors' `+0x640` matched `D-6_Static.smubin`'s HashIds
  (0x1eddc71c at (-1439.49, 1598.32), 0xe9519e32, 0x85788b73). An `fx spawn` Bokoblin had 0.
- `far4` (`trio_far.sh`, then the host to (-1426, 1622)):
  - The client owned the four, and the third peer matched them at 0.0 m. The third peer's `edmg 1 5` and the
    client's `ekill 2` synced as before.
  - The host removed placement 85788b73 (the client's kill). The client handed enemies 3, 4 and 1 to the host at
    0.0 m. The host took "enemy 1 hit by peer 1 for 5 (health 8)", and the third peer matched the host's three.
- `test-multiplayer`: the placement round trip, and 0 for a spawned entry.


## Enemy owners and spawned Yiga

- Linux, 30 FPS, god mode, gamelib `7b99c179c62b4d9c`, protocol 32, fixture build. Two or three local peers, so
  frame rates are noisy.
- `far1` (`trio_far.sh`): the host stayed at the Plateau start, and the client and third peer went to the bow camp.
  - Both claimed the four Bokoblins. The third peer handed its four over to the client at 0.0 m.
  - The third peer's `edmg 1 5` gave "enemy 1 hit by peer 2 for 5 (health 8)" on the client.
  - The client's `ekill 2` gave "enemy 2 died on peer 1" on the third peer.
- `far2`, the same with the host arriving later, before peers stopped following higher peers:
  - The host matched three of the third peer's entries.
  - The third peer handed its damaged enemy to a different host Bokoblin 6 m away, so the host had two at health 8.
- `far3`, the same as `far2` after the fix:
  - The client owned and the third peer followed it.
  - The client handed over to the host at 0.1, 5.0 and 0.0 m. The host logged "enemy 1 hit by peer 1 for 5
    (health 8)", and the third peer matched the host's entries.
  - The Bokoblin the client killed is alive on the host.
- `yp1` (`yiga_probe.sh`, host alone at (-1436, 1673)): the host's Yiga played `Disappear` and was gone, with no
  remote target. The slope is the cause. A solo `fx spawn` on the Plateau (`yigasolo1`) fought normally.
- `yiga2` (`yiga_run.sh`, host spawns, Plateau start):
  - The client spawned the copy at the host's spot and it followed. The hit and the death synced.
  - Each copy played `Disappear` once set on the host's proxy and was spawned again (3 tries).
  - The host's own Yiga did the same when it targeted the client.
- `yiga3` (host's world) and `yiga4` (client's world), with `own_player_only`: one spawn each. The hit went 72 → 62
  and the death showed on the other peer. There was no `Disappear`, and the copy stayed in view on the client.
- `bow2` (`camp_run.sh`, two peers): the client matched all four host enemies, with no claims or handovers.
- `test-multiplayer` covers:
  - the owner byte and a bad owner;
  - one ID from two owners;
  - a spawn's name and its owner check;
  - a client's table reaching only the host, and a foreign entry rejected;
  - the host's merged table, the half-table reserve and a stale client table.

  `-animations`, `-direct`, `-webrtc` and `test_game_sites.py` passed.


## Enemy sync, sixth stage

- Setup (2026-12-02): as the fifth stage (Linux, 1.9.0 + DLC, RTX 4050 Laptop, gamelib `c2b91839676cfd89`, two local
  peers at 50% render scale, `save_full`, `GOD=1`), with the 46-byte enemy message (protocol 28). Runs
  `build/m28-bombs/mold5`…`mold12`, `lyn4`, `et33` (`FPS=60`), `trio_e1` (`N=3`).
- Checked:
  - `mold5`, `mold6` (research): the Molduga's `+0x550` → `+0x268` table had one entry for Link (level 2) only while
    it closed in. Link's position was in actor `+0x1128` → `+0x1c8` and `+0x1130` → `+0x260` during and after the hunt.
  - `mold12` (final build): the host at (-4555, 3216) and the client at (-4555, 3190), both on sand. The client logged
    `noticed this player` and then followed the host's copy from 0.0 m. It logged `plays peer 0's JumpAttack` and went
    `JumpAttack` at (-4555.0, 3216.0), where the host's copy jumped. Then its own AI lunged at the client
    (`JumpAttack` at z 3190), the known gap. Its second replay landed at (-4554.0, 3215.6), against the host's
    (-4554.3, 3215.1). `mold11`: both later replays matched the host's position (to 0.1 m).
  - `mold7`…`mold10` (earlier versions): two leaders and snaps every tick (`mold7`, `mold8`), the sense dropping
    during the lunge (`mold10`, `mold11`), and both copies yielding at once (`mold10`).
  - `lyn4`: the host's copy logged `plays peer 1's FrontLargeAttack` and `HornAttackLoop`, and the fixture state log
    shows both on that copy.
  - `et33` (60 FPS, Lizalfos): two `plays peer 1's AttackTail` and two `AttackTongue`. Follow gaps were 1.5 to 5.4 m.
    The copies moved to the host together and stayed together.
  - `trio_e1`: the client matched all four camp enemies, and so did the third peer (at 0.0 to 0.1 m). On the host and
    the third peer, every copy logged `now targets peer 1` and `set on peer 1`, with 16 and 14 follow starts and 5 and
    4 replayed attacks (`JumpAttack`, `DoubleAttack`, `Attack`).
  - `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `git diff --check`. No crash or fatal line.
- Not checked: Windows, packet loss (no tool), the screen.


## Enemy sync, fifth stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0 + DLC, RTX 4050 Laptop, gamelib `c2b91839676cfd89` (347 sites,
  unchanged), protocol 28, 30 FPS cap, two local peers at 50% render scale, `save_full`, `GOD=1`, test hour 12. Runs
  `build/m28-bombs/et31`, `et32` (`notice_run.sh`, `Enemy_Lizalfos_Junior`), `bow1` (`camp_run.sh` defaults),
  `lyn1`…`lyn3`, `mold1`…`mold4` (`camp_run.sh` with other spots).
- Checked:
  - `et31` (follow at 4 m/s, snap at 10 m) and `et32` (the final pull): the host's copy (host 24 m away) logged
    `alerted for peer 1` and then fought only the client. In `et32` it followed 9 times (gaps 1.6 to 3.7 m) and
    caught up to 0.6 to 1.0 m each time. It never logged `now targets this player`. That's unlike `et29`, where it
    switched to the host.
  - `bow1`: the camp's four Bokoblins (`Bokoblin_Junior` x3, one with a bow, and the lookout `Bokoblin_Guard_Junior`
    with a bow) matched at 0.0 m. The host's copies all targeted peer 1. Its archer went `Notice`, `SignalStart`,
    `ArrowReload`, `ArrowDraw`, `ArrowShoot` (twice), then `BattleWait`/`Search`, the same sequence as the client's copy.
    The host's bow-armed `Bokoblin_Junior` stayed in `Run` near its post while the client's copy shot. Melee copies
    followed with gaps of 1.5 to 1.8 m.
  - `lyn2`: the host's Red Lynel (`Enemy_Lynel_Junior`, placed at (-1146, 152, 1276), with weapons) went `QuickTurn`,
    `DrawnWeaponToCloseBattle`, `AttackSwordNear1/2/3` at the client's remote Link. The client's copy went `DrawWeapon`,
    `Howl`, `AttackSwordNear1`, `FrontLargeAttack`. `lyn3` (final pull): `FrontLargeAttack` and `DrawBowFromWeapon`
    on the host while the client's copy did `HornAttackStart`/`Loop`/`End`. The host's copy followed with gaps of 1.5
    to 4.3 m and was moved once at 20.7 m. In `lyn1` the host fell off the ledge and lost the enemies (scan radius).
  - `mold4`: Molduga at (-4555, 137, 3256), host 40 m south, client 20 m. Both matched it. The host's copy went
    `SwimFast`, `JumpAttack` at the host (target ID -1 throughout), `SwimNormal`, then `JumpAttack` again. The
    client's copy stayed in `Wait`/`SwimNormal`, so the client didn't move on the sand. `mold1`…`mold3`: no enemy
    actor near (-2391, 119, 3733) (`fx anames Enemy_`), so that `SandwormR` didn't load.
  - `test-multiplayer` (notice position encode/decode, the host passes it on to a third peer), `-animations`,
    `-direct`, `-webrtc`, `git diff --check`. No crash or fatal line.
- Not checked: the slide by eye, three peers, Windows, 60 FPS, packet loss, a Molduga fight with both players on sand,
  Master Mode (`AoC_HardMode_Enabled`).


## Enemy sync, fourth stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `c2b91839676cfd89` (347 sites;
  `fb53ec1033739dee` with 346 sites for `et17`, before the candidate hook), protocol 27, 30 FPS cap, two local
  peers at 50% render scale, `save_full`, `GOD=1`. `notice_run.sh`: the host moves 24 m away (z 1828) before the
  spawn, both peers spawn the enemy at the same spot, and the client looks toward it from 6 m. Runs
  `build/m28-bombs/et17`…`et30`, Lynel probes `ly1`…`ly3` (one peer, gdb).
- Checked:
  - `et17`, `et19` (Bokoblin): the host's copy logged `alerted for peer 1`, went `Notice`, `Search`, `Run`,
    `NoWeaponAttack` and kept fighting the client's remote Link. Last positions: host's copy (-1030.0, 1814.5), the
    client at (-1031.1, 1814.2) in `et17`; copies 0.8 m apart in `et19`.
  - `et20` (only the candidate hook, the alert hook switched off by a temporary environment check): the host's copy
    looped `Notice`, `Warn`, `Turn`, `Hide` as in `et16`.
  - `et24` (Guardian Scout): the host's copy `NoticeTurn`, then `BeamSmall` at the remote Link; copies 0.9 m apart.
  - `et27`, `et29` (Lizalfos): the host's copy fought the client (`AttackTail`, `Catch`, `JumpAttack`). In `et29` it
    later backstepped toward the host, noticed the host natively and switched (`now targets this player`).
  - `et26` (before the engagement gate): the client's Lizalfos switched to the host's remote Link although the
    host's copy was fighting the client, then lost it (`Search`, target ID -1). Not seen after the gate.
  - `et18` (Lynel): the host's copy held the proxy as its target (`0x439`); neither copy attacked. `ly1` (one peer,
    write watch on `+0xc50`): the Lynel set its target through `0x70007a3608` from `0x700095ceb0` and
    `0x7000862ec4`. `ly3`: `0x7000868010` is called for candidate types 0 to 10 every search.
  - `et23` (Stone Talus): host's copy targeted the proxy but stayed in `SleepForwardA`; the client's woke and fought.
    `et22` (Hinox): asleep on both. `et21`, `et25`: Moblin spawns failed.
  - `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`, `test_layout.py`, `i18n_check.py`,
    `git diff --check`. No crash or fatal line in any run.
- Not checked: three peers, Windows, 60 FPS, armed enemies and bows, Molduga, an attacking Lynel, NPCs near a remote
  Link with the profile hook active. `et28` ran on the build before the gate (its fixture build failed), and `et30`
  (the `et9` walk-away steps) put the client away from its planned spot; neither is evidence either way.


## Enemy sync, third stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `c018a6c780e0bc13` (345 sites;
  `8cbd10597023a2d3` with 344 sites before the class guard), protocol 27, 30 FPS cap, two local peers at 50% render
  scale, `save_full`, `GOD=1`, `Enemy_Bokoblin_Middle` spawned at the same spot on both peers.
  Runs `build/m28-bombs/et1`…`et16` through `enemy_duo.py`. Research runs `tgt1`…`tgt50` (one or two peers, gdb).
- Checked:
  - `et1`, `et9`: the host fought it, then moved 23 m away. The host logged `enemy 1 now targets peer 1`; its copy
    ran from z 1811 to 1823 (the client stood at 1822) and kept punching and throwing rocks (`GrabAndShoot`). The
    client's copy fought the client. Host screenshot `et6/host/a.png` shows the Bokoblin beside the remote Link.
  - `et4`, `et14`, `et15`: the host left at the start, and the client walked up. The host's copy chased the client's
    remote Link and stayed within about 1 m of the client's own position, as the client moved.
  - `et5`: the host locked on to the remote Link with ZL (orange arrow) while the profile hook was active.
  - `et12`, `et16`: the client's copy noticed the client and sent the notice. The host's copy, which had never seen
    the host, took the proxy as its target and looped `Notice`, `Warn`, `Turn` without entering battle.
  - `et7`, `et8`, `et11`: a Lynel was given the proxy, but its own target link stayed empty, and it did not fight
    either player within the run. No crash.
  - `test-multiplayer` (notice carries no damage), `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`,
    `test_layout.py`, `i18n_check.py`, `git diff --check`. No crash or fatal line in any run.
- Not checked: three peers, Windows, 60 FPS, armed enemies with weapons and bows, Guardians, Hinox, Molduga,
  Taluses, a camp where several players fight several enemies.


## Enemy sync, second stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `69435b9d5dd7766d` (342 sites),
  30 FPS cap, two local peers at 50% render scale, `save_full` with the slate, Stasis and bomb flags, `GOD=1`.
  Runs `build/m28-bombs/es1`…`es4`, `eb1`…`eb3`, `eboss1`, `ebm1`…`ebm3` through `enemy_duo.py`.
  Research runs `stasis1`…`stasis7` (one peer, a message log in `stasis7/gdbmsg.out`, memory dumps).
- Checked:
  - `es3`: the host stopped a Blue Bokoblin with Stasis. The client logged `stopped by peer 0's Stasis`, its
    copy showed the native chains and lock, and it came out with the host's.
  - `es4`: the client's Stasis stopped the host's copy (`stopped by peer 1's Stasis`).
  - `eb2` (before the fix): the client's bomb took 12 from its copy (13 to 1). The host applied the report,
    and then its own copy of the blast killed its enemy. `eb3` (after): the host's copy took 10 from the
    blast, and the host applied only 2 of the client's 12. Both ended at 1.
  - `eboss1`: a Stone Talus on both peers matched (0.0 m, health 300). `fx ekill` on the host killed the
    client's copy. The host shared eight ores, and the client removed its own.
  - `ebm1`: `bloodmoon` on the host played `Demo011_0`, and the host logged `Blood Moon 1`. The client logged
    `the host's Blood Moon 1 starts this game's` and played the same cutscene (red moon screenshot).
  - `ebm3`: with the host's timer at 3000, the client's timer took the host's value and kept it (a write to the
    field alone in `ebm2` was undone every update).
  - `test-multiplayer` (table header, Stasis reactions with no damage, damage still required for hits),
    `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`, `test_layout.py`, `i18n_check.py`,
    `git diff --check`. No crash or fatal line in any run.
- Not checked: a natural midnight Blood Moon. The synthetic save's clock stays at 05:15 on the Plateau, even after
  `time 23.9`. Also not checked: Molduga, Hinox, Lynel, Stasis+ damage applied at release on both peers, three
  peers, Windows, 60 FPS.


## Enemy sync, first stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `a1809497cc783673`
  (no site change), 30 FPS cap, two local peers at 50% render scale, `save_full`, `GOD=1` (god mode
  in the peers' ini). Runs `build/m28-bombs/en1`…`en12`. Research runs `enemy1`…`enemy10` (one peer).
- Checked:
  - Host hits (`en1`, `en12`): both peers spawned a Blue Bokoblin at the same spot. The client
    matched it (0.0 m apart), played `SmallDamage` and `BlownOff` with each of the host's hits, and its
    health followed the host's (72, 67, 62).
  - Client hits (`en2`…`en4`): the host took each of the client's hits (13, 8, 3, 0), and the host's
    copy died from the client's last one. The host shared its horn and fang; the client deleted its own
    horn and showed the host's.
  - A real camp (`en5`…`en9`, four Red Bokoblins at about (-1436, 194, 1600)): the client matched all
    four. The host killed them with `fx ekill`. The host shared two Traveler's Swords, a Traveler's
    Shield, two Traveler's Bows, horns and a fang, and the client replaced each of its own with the
    host's.
  - Shared pickups (`en9`): the client took the host's horn and Traveler's Sword (the native first-discovery
    event played). The host logged `peer 1 took local item` and deleted its copies.
  - Health offset across families (`en10`): see the implementation notes.
  - Option (`en11`): with `multiplayer_sync_enemies = 0` on the host, the host tracked nothing and the
    client's copy stayed unmatched.
  - `test-multiplayer` (enemy table and hit codecs, a host and two clients routing the table and the
    hits, a forged attacker rejected), `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`,
    `test_layout.py`, `i18n_check.py`, `git diff --check`. No crash or fatal line in any run.
- Found and fixed during the checks: the weapon rule removed the client's own equipped sword, bow and
  shield (`en3`). Link's equipment and the actor in his hands are now excluded. Drops are found by the
  items that were near the body at the death, not by allocation IDs (the client's horn was missed).
- Not checked: Windows, three or more peers, 60 FPS, a client far from the host, night enemies
  (Stalkoblins), elemental damage over time, enemies dropping weapons when stunned, packet loss.


## Enemy ranks

- Linux, 30 FPS, two peers.
  - Gamelib `c2b91839676cfd89` for `rank1`–`rank3` (no hook); `7b99c179c62b4d9c` for `rank4`.
  - The host booted with `HOST_FLAGS` = every LevelSensor flag at 10 (`build/m28-bombs/host_flags_rank.txt`).
  - `camp_run.sh` with `SWMP_FIXTURE_ESTATES`.
- `rank1` (Senior kills only, enemy points 2.1) and `rank2` (all flags, enemy 427): the bow camp on the Plateau
  stayed Junior on both peers.
- `rank3`, at the Hyrule Field camp (-115, 127, 1170), HX/HZ -115/1215, CX/CZ -115/1200, with the per-update write
  only:
  - The client logged "enemy ranks follow the host: points 30500.0, weapon 366.000, enemy 427.000".
  - The host's placement at (-113.4, 1171.4) was `Enemy_Bokoblin_Dark`; the client's was `Enemy_Bokoblin_Middle`.
- `rank4`, with the hook: the first logged state of every tracked enemy matched (e2 `Dark`, e3/e4 `Junior`, the two
  `LevelSensorMode 0` Juniors).
- Not checked: three peers, leaving the lobby while ranked enemies are loaded, enemy weapon modifiers.
