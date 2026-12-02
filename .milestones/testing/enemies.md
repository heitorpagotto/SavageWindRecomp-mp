# Enemies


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
