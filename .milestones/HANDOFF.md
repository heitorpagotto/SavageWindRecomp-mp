# Current multiplayer handoff

## Enemy poses, and horse manes and gear on the pose (committed, Linux)

- **Protocol is now 37** (`SWMP_MSG_ENEMY_POSES`). No site change: the gamelib stays `a94df85075823928`. Rebuild every peer.
- **Enemy poses.** A copy that fights its own Link, or that Link hurt within 2 s, leads that enemy. It streams its place and
  bones (like a horse) while a remote player is within 60 m. A copy whose own Link isn't fighting it holds its AI and shows
  the leader's pose, at the time the leader's player is shown at. Swings, flinches, staggers, falls and the start of the
  death match that player's fight, so a copy no longer slides, freezes in the air or flinches at nothing.
  - The AI comes back when Link swings within 6 m or shoots or detonates within 40 m (for 1.2 s), when it fights him, at
    Stasis, at death, or when the poses stop. Link's own hit therefore plays at once and counts (`hit here`).
  - A copy that Link keeps hitting may never notice him. Before, nobody led then, and the other games only replayed
    `SmallDamage` (the frozen Bokoblin from the playtest). Now the hits make it lead.
- **Attached actors follow the shown pose** (one mechanism for horses and enemies, in the skinning hook):
  - A **mane** is an actor of its own (`Horse_Link_Mane*`, 33 to 75 bones). It shares the horse's bone names (`Spine_*`,
    `Neck_*`, `Head`) and plays its own clip, which is why it moved while the horse stood still. It now takes the sent bones
    by name: on the client, every mane's `Head` was where its horse's `Head` was drawn, to the millimetre.
  - **Enemy weapons, shields, bows and horns** move rigidly with the nearest bone (`Weapon_R`/`Weapon_L`). Drawn sword
    roots were within 1.5 cm of the shown hand bones.
  - **Saddles and reins** use the same code (by name if they share three bone names, rigid otherwise) but **are not checked**:
    wild horses have none, and this machine has no save with a registered horse.
- **Checked** (Linux, RTX 4050 Laptop, driver 620.73.04, 30 FPS, fixture, god mode): spawned blue Bokoblins and the
  four-Bokoblin camp at (-1436, 194, 1600), with the host watching the client's fight and the host joining in. The wild herd
  at (-812, 1170). See the verification link.
- **Not done or not checked:**
  - A ridden horse with a saddle and reins, which is what the playtest reported. Check this first with a real save.
  - Windows, 60 FPS, packet loss, three peers, Lynels and other large enemies (up to 160 bones are sent), a person watching.
  - Local Stasis aimed at a copy that shows a pose: its AI is held, so it may not take the stop. It isn't released for Stasis.
  - A copy that shows a pose ignores this game's Link until he attacks or the poses stop.
  - Bandwidth: up to 6 enemies of about 0.3 to 0.5 KB each, 20 times a second, per leading peer, relayed by the host.
  - **World objects** (the bomb barrels from the playtest) are still per game: an explosion in one game hurts its enemies,
    and the other games only see the damage. That is a separate task.
  [Implementation](handoff/enemies.md#enemy-poses) | [Horse gear](handoff/horses.md#gear-on-the-pose) |
  [Verification](testing/enemies.md#enemy-poses)
- **Harness** (`build/m28-bombs/`, not committed): `enemy_duo.py` steps with `ENEMY=Enemy_Bokoblin_Middle SAVEDIR=save_sword`
  (`f3`-`f8`, `camp2`, `camp3`), `mp2/herd.py`, `mp2/herd2.py` and `mp2/probe_rigs.py`. `fx rigs <name>` logs every model and
  bone of nearby actors, with `Head`/`Weapon_R`/`Weapon_L` positions. `tp x y z hour=12` sets noon (the synthetic save is at
  05:15, when camps sleep). The fixture builds again against the current source.

## Horse sync: real horses, riders, wild herds, ownership, PvP (committed, Linux)

- **Protocol is now 36, and the gamelib changed to `a94df85075823928`** (sites `mp_actor_ai`, `mp_horse_manager`, `mp_effect_emit`).
  Run `make gen` and rebuild every peer.
- **Horses.** Every peer has the same native horse, with its body, mane, saddle and reins. One game runs it (its rider's, or
  the first that had it) and streams its place and bones. The others hold its AI and show that pose.
- **Riders.** A mounted Link streams his posed skeleton, which has the gait, lean, swings and bow aim in it.
- **Ownership.** Anyone can ride a parked horse, but not one that is being ridden. A friend's registered horse obeys, can't be
  registered and can't be called. Its own player's whistle takes it back.
- **Wild herds.** The first game's herd is everyone's. A peer's own random herd there is removed.
- **PvP.** Hits on another player's horse count only with PvP on. A killed one dies natively for its owner (Horse God).
- **Transport fix.** The state channel kept only its newest packet, so an enemy table could replace the position batch sent just
  before it. It now keeps the newest of each message type.
- **Checked** with two and three peers at 30 FPS; see the verification link.
- **Not done or not checked:**
  - Windows, 60 FPS, packet loss, and a person watching a ride.
  - The stable's registration dialog itself (the link it reads is empty after riding a friend's horse).
  - Jumps, steep slopes, ragdoll falls, and the Giant Horse, Epona, Lord of the Mountain and Stalhorses.
  - Horses that enemies or NPCs ride stay per game. The Master Cycle Zero isn't synced.
  - If Link's own horse is unloaded in his game while a friend's game runs it beside him, he gets a plain copy of it.
  - A parked horse that a peer hits bolts about 6 m (its `Damage` clip without the native reaction).
  - The old horse alias (`SWMP_HORSE_ASSET`, `SwmpHorseAnimation`, `horse_pose`) is built but no longer shown. Remove it.
  [Implementation](handoff/horses.md) | [Verification](testing/horses.md)
- **Harness** (`build/esync/`): `hduo.py` (helpers), `h3run.py` (call, ride, hand over, leave), `h4run.py` (wild), `h5run.py` to
  `h8run.py` (`PVP=1`: damage, death, three peers, gallop), `tests.sh` (the four multiplayer test targets).

## Enemy sync follow-up 5: smoother copies, masks in a fight, travelers (committed, Linux)

- **No rebuild of the game library** (`22a8b4d5e72b9b6c`), and the protocol stays 35.
- **Less sliding.** A copy that stands keeps a gap of up to 3 m to the leader's until it moves by itself. Before, every gap over
  1.5 m was closed at 4 m/s with its feet still.
- **Stuck copies.** A copy could run against an obstacle the leader's had walked around, and stay 5 m off for a whole fight. One
  that is more than 3 m behind for 3 s is now moved to the leader's spot. (Such a copy's blocked count from follow-up 2 kept
  rising too.)
- **Masks in a fight.** An enemy from another player's fight could turn to a masked Link, doubt him with its battle bit still
  set, and stay there. A masked Link who hasn't hurt an enemy for 10 s no longer takes it from another player.
- **Travelers.** The disguised traveler disappears in the other games when their copy of the ambush Yiga spawns.
- **Checked:** the archers outside the Yiga hideout (no extra copies), the Moblin and Lynel masks, a masked player who attacks.
- **Not done or not checked:**
  - The guards inside the hideout: this save has finished that part, so they don't load.
  - Lizalfos mask: both Lizalfos stayed in `Wait`, so they may not have seen the players.
  - A removed traveler comes back in that game when the area loads again.
  - A game that was away when a placed weapon was shared still has its own.
  - A person watching a fight, and Windows.
  [Implementation](handoff/enemies.md#enemy-sync-follow-up-5)
  [Verification](testing/enemies.md#enemy-sync-follow-up-5)
- **Harness:** `slide.py` (`FX_TRACK`: every copy's position each frame, sliding time and gap), `ambush.py`, `hide.py`, `masks.py`, and
  `CMASK=1` for `fight.py`.

## Enemy sync follow-up 4: masks, idle Molduga, real Yiga ambush (committed `1e4c785`, Linux)

- **No rebuild of the game library** (`22a8b4d5e72b9b6c`), and the protocol stays 35.
- **Masks.** The 8 s rule from follow-up 2 was too short: a horn guard watches a masked player for as long as it likes, and
  two masked players in a camp got attacked. With a monster mask on, a Bokoblin, Moblin, Lizalfos or Lynel now counts as
  having noticed the player only once it fights (the battle bit).
- **Idle Molduga.** While it hunted nobody, each game's copy swam by itself, over 100 m apart. A copy now stays with its
  owner's, as long as the owner's moves.
- **Placed Yiga.** The hideout's archers share their names with ambush Yiga and were announced as spawned. Only Yiga without
  a map placement are now (not tested in the hideout).
- **Checked:** a real ambush (a disguised traveler), a shock disarm (Thunderblade), and Molduga lunges with a changing leader.
- **Closed without a change:**
  - Enemies far from a player stand still in that player's game. The game itself stops them, from between 40 and 58 m
    (Molduga at over 130 m).
  - A Yiga's sickle goes with it when it dies, in its owner's game too.
  - The blocked count on the host has shown no visible effect since follow-up 2.
- What was left open here is in the section above.
  [Implementation](handoff/enemies.md#enemy-sync-follow-up-4)
  [Verification](testing/enemies.md#enemy-sync-follow-up-4)
- **Harness:** `duo.py` (two peers kept up for `cc.py`), `range.py`, `boko_mask.py`, `mold.py`, `yigasolo.py`, `mont.py` (contact sheet).
  `Peer(gives=[(pouch slot, name, slots to unequip)])` changes an item in the scratch save, and `SWORD=` does it for `fight.py`.

## Enemy sync follow-up 3: stale targets, camp weapons, three players (committed `e1a7e94`, Linux)

- **Protocol is now 35.** The gamelib stays `22a8b4d5e72b9b6c`, so no `make gen` is needed after follow-up 2. Rebuild every
  peer.
- **Stale targets.** A remote Link is removed beyond about 50 m. An enemy that fought him kept the dead target, which
  counted as valid, so it idled (`NpcDefeatSearch`) for the rest of the fight, even after he came back. A target now counts
  only while its actor exists.
- **Duplicate camp weapons.** Some camps have weapons placed on the map that enemies grab when alerted. If one game's copy
  hadn't grabbed its shield, the shared drop landed beside the original. The owner now sends the placement with such a
  drop, and the others remove that same weapon. A placed weapon the owner doesn't share stays in each game.
- **Checked:** three players in one fight, and fights with 80 to 120 ms delay each way, reordered packets and 3% loss.
- **Decided against:**
  - Replaying rock throws. A replayed `GrabAndShoot` plays the motion without a rock; each copy throws its own.
  - Holding the blocked count at zero. Two runs each way showed no difference.
- What was left open here is in the section above.
  [Implementation](handoff/enemies.md#enemy-sync-follow-up-3)
  [Verification](testing/enemies.md#enemy-sync-follow-up-3)
- **Harness:** `ab.py` (the client moves around a camp), `trio.py` (three players), `rock.py`, and `DELAY=<ms>` for `fight.py` and
  `ab.py`.


## Enemy sync follow-up 2: copies that kept giving up, real-play checks (committed `06ac1b5`, Linux)

- **The gamelib changed to `22a8b4d5e72b9b6c`** (new site `mp_enemy_sight`). Run `make gen` and rebuild every peer. The
  protocol is still 34.
- **Copies gave up on remote players.** A melee Bokoblin's copy could switch between `Search` and `Run` several times a
  second and never fight. There were two reasons, and both are fixed:
  - An enemy loses a target outside its view unless its awareness holds that target. Awareness never holds a remote Link.
  - An enemy whose way has been blocked for 60 frames drops a player as soon as it notices them. The copy was set on the
    player again with the old count, so it dropped them at once.
- **Masked player reported as noticed.** An enemy can walk up to a masked Link for several seconds before it doubts him.
  With a monster mask on, a notice without the battle bit now takes 8 s instead of 1.5 s.
- **Checked in real play, no change needed:** a kill while the host was in a shrine, a kill during its fast travel, a skull
  camp's chest after arrival kills, a camp asleep at night (with and without its horn guard), a bow knocked away by real
  hits, and a fight with 10% packet loss.
- **Not done or not checked:**
  - A player about 30 m away that the enemy can't reach: the copy still switched between `Search` and `Walk` for a moment
    (`fix2`, after a teleport).
  - The rest is in the section above.
  [Implementation](handoff/enemies.md#enemy-sync-follow-up-2)
  [Verification](testing/enemies.md#enemy-sync-follow-up-2)
- **Harness** (`build/esync/`, see the next section):
  - New scripts: `night.py`, `night2.py`, `trip.py` (shrine, fast travel, chest), `fight.py` (real sword hits, `LOSS=10` drops
    UDP packets through `loss.so`), `stare.py` (counts each copy's states), `solo.py` with `cc.py` (drive one game by hand).
  - The state lines now end with the target block's status, distance and the blocked count.
  - `FXCLEAR=1` adds a tracer that logs which AI node dropped a target. It changes the gamelib, so set it for `sync.sh`,
    `gen.sh` and `go.sh` alike, and regenerate without it afterwards.
  - The runs inherit `SAVAGEWIND_ROMFS_OVERLAY` (the player's mods) from the desktop's environment.


## Enemy sync follow-up: kills, perception, sleepers, knocked weapons (committed `c500b9a`, Linux)

- **Protocol is now 34, and the gamelib changed to `b9d9b31f62b6b888`** (sites `mp_enemy_sleep`,
  `mp_enemy_drop_weapon`, `mp_enemy_drop_info`). Run `make gen` and rebuild every peer.
- **Kills while away.** The list was cleared on every world change, so a host that fast-traveled to the camp had
  already forgotten the kills. It now lasts as long as the lobby and travels in the enemy table, so a peer in a
  shrine, on a loading screen or joining late gets it too. It covers the open world only. A copy that loads alive
  dies natively instead of being deleted: a delete sends no death signal (a camp's chest) and sets no save flag.
- **False notices.** An alerted copy's AI targeted its own Link without having found him. That went out as a notice,
  alerted the other peer's copy, and so on without end. A copy now needs to sense or be hurt by its own Link first.
- **Monster masks.** An enemy that only doubts a masked player no longer sets the other peers' copies on them.
- **Sleeping Talus and Hinox** wake natively when a peer's copy fights.
- **Knocked weapons.** A disarm is replayed natively on every peer, and a weapon a player takes goes everywhere.
  Drops now use the enemy's real weapon links. Before, a living enemy that walked past a body had its weapons shared
  (host) or deleted (client).
- **Attacks beyond 6 m** are replayed once the copy has closed in (up to 0.5 s). Molduga is tracked to 250 m, and other
  enemies are kept to 120 m.
- What was left open here is in the section above.
  [Implementation](handoff/enemies.md#enemy-sync-follow-up)
  [Verification](testing/enemies.md#enemy-sync-follow-up)
- **Harness** (`build/esync/`, ignored, on the RTX 3070 Ti desktop; `build/m28-bombs` is only on the laptop):
  - `sync.sh` copies the sources, adds the fixture and builds in the container. `gen.sh` regenerates the game library.
  - `go.sh <script>` builds, runs and checks that the player's data folder did not change.
  - Scripts: `camp.py <run> <host x,y,z> <client x,y,z> <seconds>` (`MASK=01` keeps the mask on those peers),
    `kills.py`, `moon.py`, `leave.py`, `hinox.py`, `disarm.py`, `take.py`.
  - `d.py` disassembles the game's main module, and `cls.py` finds an AI class's vtable by name.
  - **Every peer needs `SAVAGEWIND_DATA_ROOT`.** The settings, save and cache variables alone leave `achievements.txt`,
    the rewards file and the logs in `~/.local/share/savagewind`, where a test run overwrites the player's.
    `peers.py` also mounts that folder read-only (`bwrap`).


## Enemies matched by placement, kills while away (Linux)

- **Protocol is now 33.** There's no site change, so the gamelib stays `7b99c179c62b4d9c`. Rebuild every peer.
- **Placement.** A placed enemy keeps its map placement's HashId at actor `+0x640` in 1.9.0. Spawned actors have 0.
  This was checked against `D-6_Static.smubin` for every Bokoblin at the bow camp. Table entries carry it
  (`SwmpEnemyState.placement`, 28 bytes).
  - A placed enemy now matches and hands over only to the copy with the same placement, at any distance.
  - Spawned enemies (placement 0) still go by family and 6 m.
- **Kills while away.** Every peer keeps the placements it saw die (its own copies, and dead entries in peers'
  tables), up to 128. A copy that loads alive with one of them, and isn't following a live entry, is deleted
  instead of owned. The list clears on the Blood Moon, reset and leaving.
- **Checked on Linux** (`far4`, `trio_far.sh` with `EXTRA="h:goto,-1426,205,1622 s:15 elist s:4 elist"`, 30 FPS):
  the client killed enemy 2 while the host was away. On arrival the host logged "placement 85788b73 died while this
  game was away, removed". The client handed the three survivors over at 0.0 m each (`far3`: 0.0, 0.1 and 5.0 m).
  The damaged one stayed at health 8, and the third peer matched the host's entries. `test-multiplayer` (placement
  round trip). There was no crash.
- **Not done or not checked:**
  - A kill the host never saw (it was in another area for the dead entry's 3 s) isn't known there.
  - Whether the deleted enemy's carried weapons stay behind on the host.
  - A Blood Moon with a killed placement listed.
  [Implementation](handoff/enemies.md#enemies-matched-by-placement)

## Enemy owners and spawned Yiga (uncommitted, Linux)

- **Protocol is now 32.** There's no site change, so the gamelib stays `7b99c179c62b4d9c` and no `make gen` is
  needed. Rebuild every peer.
- **Reported:** with three players, two clients together far from the host saw no enemy sync at all. A Yiga that
  appeared for the host never appeared for the client.
- **Why.** Only the host published enemies, and clients only matched the host's table. Enemies beyond the host's
  80 m scan had no ID, so hits, notices, follow and health stayed local. Ambush Yiga are spawned by one world, so the
  other peers had nothing to match.
- **Every enemy has an owner** now: the lowest peer that has it loaded.
  - The host owns everything it scans.
  - A client owns a copy that no lower peer lists after 1.5 s. It follows only lower peers' entries.
  - A client that sees a lower peer list an enemy it owns hands it over, and sends the health it lost as a hit.
  - The owner numbers the enemy, publishes its health and applies every peer's hits. Hits, notices, Stasis and spawn
    messages carry the owner (`SwmpEnemyHit.owner`), and table entries do too (`SwmpEnemyState.owner`, 24 bytes).
  - Clients send the host a table of the enemies they own (`SWMP_MSG_ACTOR_HEALTH`, owner checked). The host keeps
    each one (`client_enemies`) and adds those within 1 s to its own table, with up to half the 32 slots. Entries
    count only while their owner is in the same area.
- **Spawned Yiga.** The owner of an `Enemy_Assassin_*` from the ambush list (Junior, Junior_Npc_001/002, Middle,
  Senior, Shooter_Junior; the hideout and quest ones are excluded) sends its actor name every 2 s
  (`SWMP_ENEMY_REACTION_SPAWN`, name in `action`, now 40 bytes).
  - A peer within 50 m with no matching copy spawns one at the owner's spot after 1 s (`request_actor`), and up to
    3 times in total.
  - The copy follows the owner's entry for health, hits and death, and is never owned there. It's removed once the
    owner stops listing it for 2 s.
- **Yiga fight only their own game's Link.** A Yiga set on a remote Link (redirect, alert or candidate) plays
  `Disappear`, escapes and is removed. The host's own Yiga did this as soon as it targeted the client (`yiga2`), so
  this was already broken for every Yiga. They get no redirect, alert or notices now. Their health, hits and death
  still sync.
- **Checked on Linux** (30 FPS, god mode, fixture, gamelib `7b99c179c62b4d9c`):
  - Host away (`far1`, `far3`): the host stayed at the Plateau start, and the client and third peer went to the bow
    camp (-1432, 1622). The client owned all four. The third peer followed at 0.0 m (in `far1` it handed its own four
    over). The third peer's `edmg` took 5 on the client (13 → 8), and the client's kill was a death on the third.
  - Host arrives (`far3`): the client handed the three survivors to the host (0.0, 0.1 and 5.0 m). The damaged one
    kept health 8 through the handover hit, and the third peer switched to the host's entries.
    - `far2`, before peers stopped following higher ones: the host followed the third peer, and a later handover
      went to the wrong Bokoblin.
  - Yiga (`yiga3`, host's world; `yiga4`, client's world; Plateau start): the other peer spawned one copy, saw it
    (screenshot `yiga3/client/yiga.png`), took the 10-point hit (72 → 62) and the death. No `Disappear`.
    - `yiga2`: before Yiga kept their own player, each copy escaped and was spawned again.
  - Regression (`bow2`, two peers): the client matched all four host enemies with no claims. The host's copies
    still targeted and followed the client's.
  - `test-multiplayer` (owner field, the same ID from two owners, spawn round trip, client table to the host, the
    host's merged and capped table, a stale client table), `-animations`, `-direct`, `-webrtc`,
    `test_game_sites.py` and `git diff --check`. No crash or fatal line in any run.
- **Not done or not checked:**
  - Kills while the host was away and matching by placement: fixed above.
  - A real Yiga ambush (only fixture spawns here), Yiga position follow, and other spawned enemies.
  - Windows, 60 FPS, packet loss. Spawn notices add one control message every 2 s per owned Yiga, and each client
    sends a table every 100 ms.
  [Implementation](handoff/enemies.md#enemy-owners-and-spawned-yiga)
  [Verification](testing/enemies.md#enemy-owners-and-spawned-yiga)
- **Harness** (`build/m28-bombs/`):
  - `trio_far.sh` (three peers, the host away; `HIT`, `KILL`, `EXTRA`).
  - `yiga_run.sh` (`WHO=h|c` spawns `Enemy_Assassin_Junior`, then `edmg` and `ekill`).
  - `yiga_probe.sh` (polls `anames`; `OX/OZ` place the other peer).
  - The fixture's `elist` prints owner and copy, `fx edmg <id> <n>` takes health, and id 0 in `edmg`/`ekill` means
    the `fx spawn` actor.
  - The Yiga escapes on the slope at (-1436, 1673), so use the Plateau start.

## Enemy ranks, arrow pickups, glide bank (committed `6e347c8`, Linux)

- **Protocol is now 31, and the gamelib changed to `7b99c179c62b4d9c`.** A new site and patch, `mp_level_points`,
  means `make gen`, then rebuild both peers.
- **Enemy ranks follow the host.** Each save's level sensor (ksys LevelSensor) turns its defeated-enemy counts into
  points: overall at `+0x8`, weapon at `+0xc` and enemy at `+0x10`. The sensor is at `*(0x7001e3b998) + 0x1d0` in
  1.9.0. A placement ranks up by those points as it loads, so a host with many kills loaded a silver Bokoblin where
  the client got a blue one.
  - The host publishes its three points in its position batches (`STATE_LEVEL`, 12 bytes after the environment)
    while "Sync enemies" is on.
  - A client with "Sync enemies" on writes them into its own sensor every update. It also writes them in the new
    hook right after the game's only call to the points calculation (`0x7001186bdc`), which runs again just before
    placements rank up as areas load. The hook site is `mp_level_points`, at `0x7001540b1c` in 1.9.0.
  - Leaving the lobby puts the client's own points back.
  - Enemies already loaded keep their rank until their area loads again.
- **Arrows on the ground.**
  - A fired arrow is no longer tested for PvP hits once it has landed (it moved under 2 cm in an update). Before,
    a player standing on one, or near it when its owner picked it up, was hit.
  - A landed Normal Arrow is now collectible, like a dropped material. Other peers see the stock single-arrow pickup
    `Obj_ArrowNormal_A_01` at the owner's spot. Its native Take goes through the owner's claim, and the owner deletes
    its arrow. The pickup is held at the owner's pose, because it rolls downhill on its own (7 m in 3.5 s). Elemental
    arrows still burst.
  - Findings: `NormalArrow` (the bullet) shows no Take when spawned. `Obj_ArrowBundle_A_01` is "Arrow x5", and its
    count isn't per actor.
- **Glide bank.** The remote Link banked into a turn only on the straight `Glide`. With the stick held through a
  turn, the native blend moves to `Float_Float_F`, so the bank dropped to zero mid-turn and Link snapped upright. Now
  the sender sends the bank in every glide clip. The receiver applies it in full on `Glide`, `GlideForward` and
  `GlideBack`, and at half on the side leans, whose clips tilt Link already. Interpolation smooths the switch.
- **Checked on Linux** (30 FPS, two peers):
  - Ranks (`rank3`, `rank4`): the host booted with all 50 sensor flags at 10 (points 30500, enemy 427), at the
    Hyrule Field camp (-115, 127, 1170).
    - Before the hook (`rank3`): the host's Middle placement loaded as `Enemy_Bokoblin_Dark`, the client's as
      `Middle`.
    - With the hook (`rank4`): every tracked enemy matched by position (`Dark` at (-113.4, 1171.4), `Junior` at the
      two `LevelSensorMode 0` spots).
    - The Great Plateau never ranks up (`rank1`, `rank2`).
  - Arrows:
    - `arr2`: the client stood on the host's landed arrow and kept 12 hearts, with no PvP hit.
    - `arr4`, `arr5`: the client saw "Arrow / Take" and took one arrow ("Arrow" notification), and the host logged
      "peer 1 took local item 1".
    - `pick2`–`pick6` (one peer): the pickup candidates above.
  - Glide (`glide1`–`glide4`): the receiver plays the host's dominant lean clip. Terrain blocked the screenshots,
    so the bank change isn't confirmed by eye.
  - `test-multiplayer` (level points round trip; a client's points are never taken; out-of-range points aren't
    sent), `-animations`, `-direct`, `-webrtc`, `test_game_sites.py` and `git diff --check`.
- **Not done or not checked:**
  - Check the glide by eye on a real session.
  - Only Normal Arrows can be collected; Ancient Arrows can't.
  - Three peers for ranks and pickups.
  - Weapon modifiers that enemies carry (they come from the weapon points) aren't checked.
  - Bosses and Taluses are still unsynced.
  [Enemy implementation](handoff/enemies.md#enemy-ranks)
  [Verification](testing/enemies.md#enemy-ranks)
- **Harness** (`build/m28-bombs/`):
  - `pvp_duo.py goarrow[:m]` (the client walks to the host's landed arrow).
  - `anim_duo.py TRACK=1` (the client's camera follows the host).
  - `arrowpick_solo.py`, `arrowpos_solo.py`, and the fixture's `fx life <n>`.
  - `host_flags_rank.txt` (the 50 sensor flags at 10, for `HOST_FLAGS`).

## PvP follow-up 2: Wizzrobe check, the dark star, three peers, 60 FPS (committed `58e943f`, Linux)

- Builds on `5ecc7fe`. Protocol 30 and gamelib `c2b91839676cfd89` are unchanged.
- **The dark star was the hit stop, not the spark.** At a 0.05 step, Death Mountain's smoke plume drew as a dark
  star of rays. That happened with the spark turned off too (`pvp51`). At 0.15 (`pvp53`) and 0.3 (`pvp52`) it was
  clean. `HIT_STOP_SCALE` is now 0.2 and the stop lasts 100 ms: about three frames at ratio 0.24 at 30 FPS, and four
  at 0.10 at 60 FPS.
- **Spark is now `Chemical_Flint`.** It throws a dense burst of orange sparks at the hit point. `Chemical_Spark`'s
  sparks flew high above the hit (seen with the new fixture command `fx place`, `spark1`). `pvp54` shows the Flint
  sparks on the remote Link, with no star.
- **Wizzrobe rejection works** (`pvp47`, at the placed Fire Wizzrobe in D-6, (-1696, 231, 1388), host holding a Fire
  Rod).
  - The Wizzrobe casts `FireRodLv1Fire`, the same bullet as Link's rod. Placed Wizzrobes get their rod from the
    map's `EquipItem1`, which is why the `fx spawn` one never cast.
  - Two of its bullets came within 2.5 m of the host's hand. Both logged "came at Link" and weren't taken.
  - Three more appeared 2.8 to 5.6 m away, which the old 6 m rule would have counted as Link's.
  - Only Link's own bullet (0.8 m from the hand) counted, and it hit the client.
- **Rod splash.** A rod bullet flies flat for about 60 m and bursts where it lands (`pvp50`: gone at (-993.9, 213.8,
  1760.3), not expired). That burst point goes to the same `send_pvp_splash` the arrows use. A rod burst beside the
  client would need a wall behind it, so it hasn't been staged in game.
- **Three peers** (`pvp55`, `N=3`, client with a Flameblade): one swing hit both the host and the third peer.
  - The host applied its own hit and passed the third peer's on.
  - Both burned and took 24 damage, and each showed the other's fire on its remote Link.
- **60 FPS** (`pvp56`, `pvp57`): armor still turned a 5 into 1 (5 − 9), the hit stop ran at ratio 0.10 with the
  interval kept at 1, and a Fire Arrow was a direct hit (fire, then 5 damage).
- Four multiplayer test targets pass.
- **Still open (Windows ignored):**
  - Food defense: needs the buff's storage traced.
  - Grass fire spreading on the target's game.
  - A rod burst beside a player.
  - Packet loss: hits use the reliable control channel, but the transport has no loss setting to test it with.
  - A frozen remote Link shows glints, not the white body.
  [Verification](testing/pvp.md#pvp-follow-up-2)
- **Harness** (`build/m28-bombs/`):
  - `pvp_duo.py` gains `N=3` (`THIRD_SAVE`, `t:` steps, `hp` prints `health2`) and `rodoff:<m>`.
  - `spark_solo.py <keys...>` places effect keys in front of a single Link, using `DX`/`DZ`.
  - The fixture's `fx place <key> [dx dy dz]` plays a key on Link at an offset with `place_effect`.

## PvP follow-up: head-height arrow hits, frozen glints, more checks (committed `5ecc7fe`, Linux)

- Builds on the second stage (committed `d5304ec`). Protocol 30 and gamelib `c2b91839676cfd89` are unchanged.
- **Head-height arrow hits.** The remote Link's own collider stops an arrow above our body capsule, about 2 m over
  his feet. The direct test missed those hits, and in `pvp26`–`pvp29` and `pvp40` they only counted as splashes. An
  arrow's last step (the one after it vanished) now tests with 0.4 m of extra reach instead of 0.1 m. `pvp41`: an Ice
  Arrow is a direct hit again: ice, then 5 damage, 12 → 5.
- **Frozen on the remote Link.** An ice hit also holds `Player_GameRom`'s `Frozen` for 3 s on the target's remote
  Link, after the ice burst. On screen (`pvp41`), the other peer sees ice glints on him. The white frozen body the
  target sees is a material change, not an effect, so other peers still don't see it.
- **Checked:**
  - Thunderblade (`pvp42`): the shock burst took the client from 12 to 1. The 22 damage that followed logged
    "(not taken)" because of the shock's invincibility, as with Shock Arrows.
  - Ice and Shock Arrow splashes (`pvp43`, `pvp44`, `pvp45`): sent at 3.2 and 2.6 m, and the client's game played
    `ExpandIceField`/`ExpandElectricField` there. Neither reached the client (12 kept), so the game's own burst
    reach is smaller than that. `shootoff` always lands about 1.5 m short of the client's first spot.
  - Four multiplayer test targets.
- **Still open:**
  - Wizzrobe rejection: `pvp46` kept the Fire Rod drawn for 60 s and logged every rod bullet. The spawned Fire
    Wizzrobe never fired one. A Wizzrobe from `fx spawn` likely has no rod, since map placements give them one. Test
    it at a placed Wizzrobe.
  - The spark's dark flare, food defense and set bonuses, and grass fire on the target's game. These are unchanged
    and need research.
  - A rod bullet's splash, three peers, Windows, 60 FPS and packet loss.
  [Verification](testing/pvp.md#pvp-follow-up)

## PvP, second stage: splash, elemental blades, armor, hit feedback, rod ownership (committed `d5304ec`, Linux)

- **Protocol is now 30.** The hit message gains a source, `splash`. It has an element and no damage. There's no
  site change, so the gamelib ID stays `c2b91839676cfd89` and no `make gen` is needed. Rebuild both peers.
- **Splash.** When a Fire, Ice, Shock or Bomb Arrow bursts, or a rod's bullet bursts, the attacker sends a splash to
  every other player within 3 m (4 m for a blast). The player it hit directly is left out. That player's game plays
  the native burst (`ExpandFireField`, `ExpandIceField`, `ExpandElectricField`, `Explode`) at the burst point, and the
  burst's own reach and damage decide what happens. Other peers don't show an element on the target for a splash.
- **Elemental blades.** Variants 033, 034 and 035 of the sword, two-handed and spear families are the Flame, Frost
  and Thunder weapons (from ActorInfo: price 150, attacks 24/20/22, 34/30/32, 24/20/22). A swing with one carries
  fire, ice or shock, the same way as an elemental arrow: the burst first, and the weapon's damage 1.5 s later.
- **Armor.** The armor catalog now keeps each piece's `armorDefenceAddLevel` (its defense at that star level). The
  target takes the total off the weapon's damage, down to a minimum of 1 quarter heart. Food buffs and set bonuses
  aren't counted. Element bursts use the game's own damage.
- **Attacker feedback.** On a direct hit the attacker sees `Chemical_Spark` at the hit point, played on the remote
  Link (`Player_GameRom` has no hit key, and `GuardJustHit` whites out the screen). A swing also triggers a hit stop:
  `framepace_hit_stop` scales the game's step by 0.05 for 80 ms, with no catch-up afterwards. It only works while
  frame pacing is on.
- **Rod ownership.** A rod bullet counts as Link's only if it appears within 2.5 m of his `Weapon_R` bone and its
  first horizontal step moves away from him. A bullet that moves toward him is logged ("came at Link") and not taken
  again.
- **Checked on Linux** (30 FPS, two peers, client at 3 hearts):
  - Flameblade (`pvp21_flame`): fire, then 24 damage, and the client died. Frostblade on a client in the Hylian set
    (`pvp37_frost`): ice, then 11 damage (20 − 9).
  - Armor (`pvp25_armor`): Traveler's Sword on the Hylian set did 1 damage (5 − 9); 12 → 11.
  - Hit stop (`pvp25_armor`, framepace log): three frames at ratio 0.050 after the hit, nothing owed, interval
    unchanged. Spark (`pvp24_spark`, screenshots): orange sparks fly from the hit, but the flare draws as a dark
    star of rays (the same with `GuardJustHit`).
  - Splash: a Bomb Arrow on the ground 3 m from the client (`pvp30_bomb`) played `Explode` there on the client's
    game (12 → 1). At 5.6 m (`pvp31_far`), nothing was sent and the client kept 12. A Fire Arrow next to the client
    (`pvp27_fire`) played `ExpandFireField` there. In `pvp26` to `pvp29` a Bomb Arrow burst on the client's head,
    above the hit capsule. The direct test missed it, and the splash caught it.
  - Fire Rod direct hit with the new ownership test (`pvp32_firerod`, `pvp35_wizz`): the bullet was claimed and hit.
  - `test-multiplayer` (`pvp_test`: a splash round trip; a splash with damage or without an element is rejected),
    `-animations` (blade elements), `-direct` and `-webrtc`. `i18n_check.py` is unchanged and `git diff --check`
    passes.
- **Not done or not checked:**
  - Wizzrobe rejection: a spawned Fire Wizzrobe (`pvp36_wizz`, `fx spawn`) never fired a rod bullet within 20 m in
    40 s, so the rejection path hasn't run in game.
  - A rod bullet's splash (bullets fly flat, so the harness can't easily land one beside the client), and the Ice
    and Shock Arrow splashes.
  - Fire spreading through grass is still the attacker's alone. The target only gets the burst at the landing point.
  - A splash's native `Explode` on the target's game also hurts that game's enemies; direct Bomb Arrow hits already
    did this.
  - The spark's dark flare (likely a renderer blend issue). `Player_GameRom` also has a `Frozen` key, which may
    fix the open "native frozen block on the remote Link" item.
  - Three peers, Windows, 60 FPS and packet loss.
  [Implementation](handoff/pvp.md#pvp-second-stage)
  [Verification](testing/pvp.md#pvp-second-stage)
- **Harness** (ignored, local, `build/m28-bombs/`): `pvp_duo.py` gains `shootoff:<m>` (the host aims at the client's
  feet with `AIMPITCH`, default -12; the client steps `m` metres aside; then the host releases), `SPARK=1`
  (attacker screenshots through each swing) and `FPLOG=1` (the host's framepace log). New saves:
  `save_pvp_flame`, `_frost`, `_thunder`, `_armor` (Hylian set) and `_splash`.

## PvP and arrow sync, first stage (committed `c5cae26`, Linux)

- **Protocol is now 29.** It adds the PvP hit message and the host's PvP flag in its position batches. There's no
  site change, so the gamelib ID stays `c2b91839676cfd89` and no `make gen` is needed. Rebuild both peers.
- **Option.** "Players can damage each other (PvP)" on the multiplayer page (`multiplayer_pvp`). It is off by
  default and translated, and the host's choice applies to everyone.
- **With PvP on:**
  - Swings, arrows and magic-rod bullets hurt other players. The attacker's game finds each hit on a remote Link
    (the swing trail's hand path, the arrow's or bullet's flight), and the host passes it on.
  - The target's game applies it natively: the damage and flinch through Link's damage component (actor `+0x840`,
    add at vtable `+0x178`), and a lethal hit is the native death.
  - Fire, Ice and Shock Arrows and the Fire, Ice and Lightning Rods burn, freeze or shock the target with the native
    Chuchu bursts (`ExpandFireField`, `ExpandIceField`, `ExpandElectricField`). The weapon's damage follows 1.5 s
    later. Without the delay, the damage's invincibility stops the burn.
  - A Bomb Arrow hit is the native `Explode` at the hit. Every other peer shows the element on the target's remote
    Link.
- **With PvP off:** nothing hurts another player. Another player's Remote Bomb plays its blast without the `Explode`
  bullet, and the enemies still take the owner's reported damage.
- **Arrow sync (always on):**
  - A shot arrow is published in the item slots. Peers see it fly and land, and it stays until the shooter picks it
    up (others can't take it).
  - Elemental arrows show `Shot` in flight. Fire, Ice, Shock and Bomb Arrows play their native chemical burst on
    every peer where they land.
- **Checked on Linux** (30 FPS, two peers, 3-heart client):
  - Swings both ways: 12 → 7 quarter hearts. A second swing logged "(not taken)", the native invincibility.
  - A Normal Arrow hit. Fire burned the client and the host saw its proxy burn. Ice froze it (12 → 5), and Shock
    took it from 12 to 1.
  - The Bomb Arrow and the three rods hit and played their elements.
  - PvP off: swings, fire arrows and a bomb beside the client left all 12 quarters, and the blast still showed.
  - A landed arrow's alias sat at the host's arrow (to 0.01 m) and went when the host picked it up.
  - The four multiplayer test targets (new `pvp_test`), i18n and `git diff --check`.
- **Not done or not checked:**
  - Splash damage on a player: only the player a Bomb Arrow, fire or rod bullet hits directly is hurt.
  - Elemental blades (plain damage), armor defense, and the attacker's hit feedback.
  - Three peers in game, Windows, 60 FPS and packet loss.
  [Implementation](handoff/pvp.md#pvp-and-arrow-sync-first-stage)
  [Verification](testing/pvp.md#pvp-and-arrow-sync-first-stage)
- **Harness** (ignored, local, `build/m28-bombs/`):
  - `pvp_duo.py` (`PVP=1`, `HOST_SAVE`, steps `face`, `swing`, `cswing`, `shoot`, `bomb`, `hp`), the `save_pvp*`
    saves, `keep.py` (persistent peers) with `c.py`, and `mem.py`.
  - Fixture `mp pvp 0|1`, `fx pdmg` (calls Link's damage add), and `mp status` now has `health0..2`.

## Enemy sync, sixth stage: Molduga, replayed attacks, quieter notices (uncommitted, Linux)

- **Protocol stays 28**, but its enemy message changed again: it is 46 bytes now and carries an attack name. Both
  peers need this build. There's no site change, so the gamelib ID stays `c2b91839676cfd89` and no `make gen` is
  needed.
- **Molduga.** It never uses the target block. It hunts what its awareness finds in a third sense table
  (`+0x550` → `+0x268`). A Molduga copy now:
  - reports its own player while it senses that player, and for up to 6 s more while in `SwimFast` or an attack
    state (the sense entry drops during the lunge);
  - leads only when no lower peer's copy is reporting; otherwise it follows that lower peer's copy.

  A follower is placed level with the leader's predicted position every frame, which is out of sight under the sand.
  It replays the leader's attacks. It skips the nearest-player choice and the target hooks.
- **Replayed attacks.** The leading copy sends each layer 0 state whose name contains `Attack`
  (`SWMP_ENEMY_REACTION_ACTION`). A copy that follows that peer within 6 m plays the same state, and its AI carries
  on from there, as after a replayed hit.
- **Quieter notices.** A notice goes out every 250 ms only while the copy has moved 25 cm since the last one, and
  every 1 s otherwise. Followers predict the leader from the speed between its last two notices (up to 0.5 s ahead,
  30 m/s), and a notice counts for 1.5 s. The pull is now level. A snap happens at most every 2 s, and it's still
  full 3D. "Stopped following" logs give the reason.
- **Checked on Linux** (30 FPS unless noted, god mode):
  - Molduga (`mold12`, host and client 26 m apart on the sand at (-4555, 3216)/(-4555, 3190)): both copies sensed
    their players together. The client's copy followed the host's from the start and played the host's `JumpAttack`
    at (-4555.0, 3216.0), the host copy's spot. In `mold11` it replayed both of the host's later attacks at the same
    spots (to 0.1 m). `mold7`…`mold10` were the steps there: two leaders, flicker, a livelock and dropped hunts.
  - Lynel (`lyn4`): the host's copy replayed the client's `FrontLargeAttack` and `HornAttackLoop`, and its own state
    log shows them playing. The client's sword combos came while the copies were more than 6 m apart, so they weren't
    replayed.
  - Lizalfos at 60 FPS (`et33`): replayed `AttackTail` and `AttackTongue` twice each. Gaps were 1.5 to 5.4 m. Later
    the host's copy turned to the host, and the client's copy switched to the host and followed, so they stayed
    together.
  - Three peers (`trio_e1`, the bow camp; host 68 m away, client 25 m, third 45 m): on the host and the third peer,
    all four copies targeted the client, followed (16 and 14 follow starts) and replayed attacks (5 and 4). The host
    passed the client's notices on to the third peer.
  - `test-multiplayer` (action round trip, an action without a name, an unterminated or unprintable name, a notice
    with a name), `-animations`, `-direct` and `-webrtc`, plus `git diff --check`. No crash or fatal line.
- **Not done or not checked:**
  - Once a leading Molduga's hunt ends, a follower whose own AI had already locked onto its own player can lunge at
    that player locally (`mold12`). The other peer doesn't see that lunge.
  - The 80 m scan radius on the host loses a Molduga that knocked the host far away. It comes back with a new ID,
    and the client's copy loses its match (`e9`/`e10` in `mold5` and `mold12`).
  - Packet loss: there's no loss knob in the transport, so it isn't tested. Notices travel on the reliable control
    channel, so a lost one arrives late, not out of order. Expect at most 4 per second for each moving engaged enemy,
    1 per second when it stands, plus one per attack state.
  - Windows can't be tested on this machine. The slide and the replayed attacks haven't been looked at on screen.
- **Harness** (ignored, local): `enemy_duo.py` takes `N=3` (third peer, `t:` steps, `PIN_THIRD`). New fixture
  commands:
  - `fx aware <name>` logs the awareness tables of the first actor whose name contains the text.
  - `fx esearch <name>` searches that actor two pointer levels deep for Link's actor, unit and position. It writes
    `esearch_N.txt` in the peer folder.
  [Implementation](handoff/enemies.md#enemy-sync-sixth-stage)
  [Verification](testing/enemies.md#enemy-sync-sixth-stage)

## Enemy sync, fifth stage: copies converge on the fighting copy (uncommitted, Linux)

- **Protocol is now 28** (the notice carries a position). There's no site change, so the gamelib ID stays
  `c2b91839676cfd89`. Rebuild both peers; there's no need to regenerate. Everything runs only while "Sync enemies" is on.
- **What changed.** The copy that fights its own player leads. Its notice now goes out every 250 ms (was 2 s) and
  carries that copy's position. A copy on another peer whose battle target is that player's proxy is pulled toward
  the leader when it is more than 1.5 m away. The pull stops at 1 m. It moves at 4 m/s, or at the gap's own size per
  second when the gap is wider, on top of the AI's own movement. From 20 m the copy is moved there at once. The move
  uses the native matrix setter (`mp_presence_move`, motion kept). A copy that is stopped (Stasis) or that has noticed
  this game's Link doesn't follow.
- **Checked on Linux** (two local peers, 30 FPS cap, god mode, gamelib `c2b91839676cfd89`):
  - The `et29` split is gone. In `et31` and `et32` (Lizalfos, the `notice_run.sh` setup), the host's copy fought
    the client's remote Link for the whole run and never switched to the host. Backsteps opened gaps of 1.5 to 6 m,
    and each closed to about 1 m.
  - Placed archers (`bow1`, the camp at (-1432, 194, 1597) west of the Temple of Time; the host 68 m away, the client
    25 m): the client matched all four copies at 0.0 m. The host's copy of the lookout archer (`Bokoblin_Guard_Junior`)
    went `Notice`, `Signal`, `ArrowReload`/`ArrowDraw`/`ArrowShoot` at the client's remote Link, as the client's own
    copy did. All four host copies targeted the client, and the melee ones followed their leaders.
  - Lynel (`lyn2`, `lyn3`, the Red Lynel placed at (-1146, 152, 1276) south of the Plateau in normal mode; Master
    Mode isn't needed): the host's copy targeted the client and ran `DrawnWeaponToCloseBattle`, then
    `AttackSwordNear1-3` and `FrontLargeAttack` at the client's remote Link. Each copy still picks its own attacks:
    once, the client's copy did a horn charge while the host's drew its bow, and the host's copy was moved 20.7 m.
  - Molduga (`mold4`, the one at (-4555, 137, 3256) in A-8): copies matched and health syncs, but Molduga never
    sets the `+0xc48` target block (target ID -1 even in `JumpAttack`). It gets no notices, redirects or pull.
    Each copy hunts its own player by sand vibration (the host's copy attacked the host twice while the client's
    copy waited). The `SandwormR` at (-2391, 119, 3733) didn't load with this save (`mold1`…`mold3`).
  - `test-multiplayer` (the notice position round trip, and the host passing it on), `-animations`, `-direct` and
    `-webrtc`, plus `git diff --check`. No crash.
- **Not done or not checked:**
  - Molduga targeting and position (see above). Stone Talus wake-up and Hinox are unchanged from the fourth stage.
  - Only position converges. Actions don't, so the copies can play different attacks. The pull slides the copy,
    which hasn't been looked at on screen yet.
  - Notices now go out at 4 Hz per engaged enemy, per peer, on the reliable control channel (32-entry queues).
    That's fine for a camp, but large fights and packet loss haven't been checked.
  - Three peers, Windows, 60 FPS.
  [Implementation](handoff/enemies.md#enemy-sync-fifth-stage)
  [Verification](testing/enemies.md#enemy-sync-fifth-stage)
- **Harness** (ignored, local, `build/m28-bombs/`): `camp_run.sh` (placed enemies: the host waits at `HX/HY/HZ`, the
  client goes to `CX/CY/CZ` and looks `LOOK`; it clears the Slate tutorial event after each teleport). With
  `SWMP_FIXTURE_ESTATES=1` (set by `camp_run.sh`), the fixture logs every tracked enemy's layer 0 state with its name,
  position, target ID, target peer and follow flag (`[fixture] e<id> ...`). `fx anames <text>` lists live actors whose
  name contains the text, and `elist` now prints names. `tools/byml.py` reads map placements (BYML), and `tools/find.py <name part>
  <smubin...>` lists enemies with their weapons and the Master Mode flag. Use the DLC copies in
  `extracted/aoc1/Map/MainField/<section>/`. The Plateau is in D-6 and the Gerudo Desert in A-8 to C-8.

## Enemy sync, fourth stage: unaware copies join the fight (uncommitted, Linux)

- **Two new sites** in the enemy group (`mp_enemy_alert_level`, `mp_enemy_player_candidate`), so **regenerate**
  (`make gen`) and rebuild both peers. The gamelib ID is now `c2b91839676cfd89` (347 sites). Protocol stays 27.
  Everything runs only while "Sync enemies" is on.
- **What changed.** A copy that never saw its own player now goes into battle when a peer's copy notices that peer's
  player. Before, it only went on alert (`Notice`, `Warn`, `Turn`). Perception stays native and still sees only
  the local Link. While a peer's notice holds (3 s, renewed every 2 s), two hooks treat that peer's player as found:
  - The alert action's awareness level for its target (`0x700088d020`) returns "found" (2). Bokoblins and
    Lizalfos go through it.
  - The player candidate of the enemy target search (`0x70008689a0`) hands over the peer's proxy (link, matrix,
    position), which becomes the battle target. Guardians and Lynels find targets this way.
- **Switching is gated.** A copy now goes after a remote player only while that player's own copy of the enemy fights
  them (a notice from that peer within 3 s). Without this, a copy that wandered near a player whose own copy was idle
  switched to that player, so each game showed the enemy after a different player, and the copy lost the proxy
  (`et26`: `Search`, target ID -1).
- **Checked on Linux** (two local peers, 30 FPS cap, god mode, gamelib `c2b91839676cfd89`; the host stands 24 m
  away and never sees the enemy; the client walks up):
  - Bokoblin (`et17`, `et19`): the host's copy went `Notice`, `Search`, `Run`, then kept attacking the client's remote
    Link, ending 0.8 to 1.1 m from the client's real position. With only the candidate hook (`et20`) it looped
    `Notice`/`Warn`/`Turn`/`Hide`, so both hooks are needed.
  - Guardian Scout (`et24`): the host's copy turned and fired `BeamSmall` at the client's remote Link. The two copies
    stayed about 1 m apart.
  - Lizalfos (`et27`, `et29`): the host's copy fought the client (`AttackTail`, `Catch`, `JumpAttack`).
  - Lynel (`et18`): the host's copy now takes and keeps the client's proxy as its target (empty in `et7`), but
    neither copy attacked. A Lynel spawned by the fixture stays passive even toward its own player (`ly1`), probably
    because it has no weapons.
  - Stone Talus (`et23`): the host's copy took the proxy as target but stayed asleep (`SleepForwardA`) while the
    client's copy woke and fought. Taluses wake another way.
  - Hinox (`et22`): asleep on both peers, nothing to compare. A Moblin did not spawn on the Plateau (`et21`, `et25`).
  - All four multiplayer test targets, `test_game_sites.py`, `test_layout.py`, i18n and `git diff --check`. No crash.
- **Not done or not checked:**
  - Copies still split when their positions do. In `et29` the host's Lizalfos backstepped toward the host, noticed
    the host natively and fought the host while the client's copy fought the client. Converging enemy positions is
    the next step.
  - Stone Talus wake-up, Hinox, Molduga, bow-armed enemies (the fixture cannot give a spawned enemy weapons), and a
    Lynel that really fights.
  - The profile hook side effect: a static look at callers of `0x700120cf00`/`0x700120cdf0` outside enemy AI found
    only flag updates, with no player-class casts after a "Player" answer. Nothing was checked in game near NPCs.
  - Three peers, Windows, 60 FPS.
  [Implementation](handoff/enemies.md#enemy-sync-fourth-stage)
  [Verification](testing/enemies.md#enemy-sync-fourth-stage)
- **Harness** (ignored, local, `build/m28-bombs/`): `notice_run.sh` (the `et16` setup: the host 24 m away and the
  client walking up; `RUN`, `ENEMY`, `EXTRA` steps), `esum.sh <run>` (enemy lines, state sequence, last positions;
  in `elist`, `peer N` is the target peer plus one, 0 for this game's Link). `gdbbrk.py` gained `BRK_NEAR=<actor>`
  (only calls whose x0 points into that actor, logged as `actor+<off>`; `enemy_duo.py` sets it with `BRK_INSIDE=1`)
  and `BRK_X2W=1` (the word at x2). `fixture/mkpatched.sh` anchors on the target-choice line in
  `update_enemy_targets`, so update it when that line changes.

## Enemy sync, third stage: enemies fight every player (committed `afa10c9`, Linux)

- **Protocol is now 27**, and there are **three new sites** in the enemy group (`mp_enemy_target`,
  `mp_enemy_target_link`, `mp_profile_player`), so **regenerate** (`make gen`) and rebuild both peers. The gamelib
  ID is now `c018a6c780e0bc13` (345 sites). Everything runs only while "Sync enemies" is on.
- **What changed.** Each peer still runs its own copy of every enemy, and damage stays native: a player is hurt only
  by the copy in their own game. On top of that, each copy now goes after the nearest player, local or remote, so
  every peer sees the enemy chase and attack the same player. When a remote Link is nearer to an enemy than this
  game's Link by 2 m (within 30 m), the copy is given that player's proxy as its target. Hits on the proxy do
  nothing; the remote player's own copy does the real attacking.
- **How (1.9.0).** An enemy keeps its battle target in a block at `+0xc48` (a process link at `+0xc50`).
  `0x70007a3608` sets it, and the AI calls it only when the target is not the one it expects. The presence tick
  sets it when the choice changes, and an entry hook swaps the player's link for the proxy's on the AI's own
  calls. Enemy AI then chooses its engagement range, approach and attacks by the target's actor **profile**
  (`"Player"`, `"NPC"`, other). The proxy's profile is `MapConstActive`, so the profile check (`0x700120cdf0`) is
  hooked to answer "Player" for the current proxies. Without that, the enemy only turned and taunted.
- **Noticing.** Perception is native and sees only the local Link. A copy that notices its own player reports it
  (`SWMP_ENEMY_REACTION_NOTICE`, no damage, routed like hits, repeated every 2 s). Other peers set their unaware
  copy on that player's proxy. That copy turns toward that player and goes on alert (`Notice`, `Warn`), but stays out of battle
  until it notices its own player or the remote player gets nearer to an already-fighting copy.
- **Checked on Linux** (two local peers, 30 FPS cap, god mode, Blue Bokoblin, gamelib `c018a6c780e0bc13`):
  - The host fought it, then moved 23 m away (`et1`, `et9`). The host's copy switched to the client, ran 12 m to
    the client's remote Link and kept punching it and throwing rocks. The client's copy fought the client.
  - The host left before the fight and the client walked up (`et4`, `et14`, `et15`). The host's copy chased the
    client's remote Link and stayed within about 1 m of where the client really was.
  - Lock-on (ZL) on the remote Link still shows the orange arrow (`et5`).
  - All four multiplayer test targets, `test_game_sites.py`, `test_layout.py`, i18n and `git diff --check`. No crash.
- **Not done or not checked:**
  - A copy that never noticed its own player only goes on alert for a remote one (`et16`: `Notice`, `Warn`, `Turn`
    loop). Done in the fourth stage above.
  - A **Lynel** keeps no target in that block. Its copy was never redirected, so it ignores remote players as
    before. Other families with their own AI class (Guardians, Taluses, Hinox, Molduga) are not checked.
  - The profile hook makes proxies count as "Player" in every check that uses `0x700120cdf0` while enemy sync is on.
    Lock-on still works. Watch for other places that treat the remote Link differently now (NPC reactions,
    Guardian lasers).
  - Three peers, Windows, 60 FPS.
  [Implementation](handoff/enemies.md#enemy-sync-third-stage)
  [Verification](testing/enemies.md#enemy-sync-third-stage)
- **Harness** (ignored, local, `build/m28-bombs/`): `enemy_duo.py` gained `brk:<h|c>:<f_...>` (gdb
  `gdbbrk.py`; `BRK_ENEMY=1` keeps only calls whose `[x0+8]` is the enemy), `bw:<h|c>` (watch the alert action's
  target slot), `rw:<h|c>:player+<hex>|proxy+<hex>` (read-watch, `gdbrwatch.py`) and `slot:<h|c>[:ro]`.
  `probe_enemy.py` gained `watchp:<off>:<off>…`, `rwatch:`, `brk:`, `scanslot` (`memscan.py`, pointer paths through
  `/proc/<pid>/mem`) and takes `EDX`/`SPAWN_WAIT`. Fixture: `fx efind [ptr]`, `fx etarget <slot|+off> [link|self]`,
  `fx eoverride` (the latest spawned actor stands in for peer 1's proxy), `fx eprofile` (names a proxy's profile
  "Player"); `fx spawn` can now spawn a second actor. `elist` logs each enemy's target link and target block.
  Spawn on both peers at one world spot with per-peer `fx spawn` offsets (see `et16`); the Plateau spawn has
  cliffs 15 m behind and to the side, and a teleport to z 1840 falls through the ground.

## Enemy sync, second stage: Stasis, bombs, bosses, Blood Moon (committed `9602202`, Linux)

- **Protocol is now 26**, and there is a **new site** (`mp_actor_message`, its own optional group), so
  **regenerate** (`make gen`) and rebuild both peers. The gamelib ID is now `69435b9d5dd7766d` (342 sites).
  Everything below runs only while "Sync enemies" is on (the host's setting decides what is sent).
- **Stasis on enemies.** Stasis sets bit 6 of the enemy's actor flags (`+0x518`). The peer whose own Stasis
  stopped its copy reports it, and the other peers stop theirs with the same native message the rune sends
  (`0x03000003`, through the Cryonis manager's messenger). The enemy keeps the native countdown itself, so
  the copies come out together. A release message (`0x03000004`) follows the caster's release, with a 30 s safety
  limit. A frozen copy can be hit on every peer, and those hits are reported as usual.
- **Other players' bombs.** The bomb's owner reports the damage its blast did. Peers do not report damage that
  enemies take within 10 m and 1.5 s of a peer's blast. The host nets the damage its own copy took from that blast
  against the owner's report, and the owner holds its report for 0.6 s so the blast reaches the host first.
- **Overworld bosses** are synced like other enemies: Hinox, Stalnox, Talus, Molduga and Lynel. Pebblits are
  their own family. The Divine Beast bosses and Ganon stay unsynced.
- **Blood Moon.** The host counts its Blood Moons (the `Demo011_0` cutscene starting, from the midnight check or
  the game's own memory-relief Blood Moon) and sends the count and its Blood Moon timer in the enemy table. A
  client whose count falls behind asks for the game's own Blood Moon (the path behind Cheats > Blood moon now). It
  waits until that client is back in the open world. The client's timer follows the host's, but stays below due
  (2520) within 1 h of its own midnight, so it cannot have a Blood Moon of its own or a second one.
- **Checked on Linux** (two local peers, 30 FPS cap, god mode, gamelib `69435b9d5dd7766d`):
  - Host's Stasis (`es3`): the client's copy stopped with the native chains and came out with the host's.
  - Client's Stasis (`es4`): the host's copy stopped.
  - Client's bomb (`eb3`): the client's copy took 12, the host's took 10 from its copy of the blast, and the host
    applied only the 2 extra. Both ended at health 1.
  - Stone Talus (`eboss1`): matched at 0.0 m with health 300. The host's kill was a death on the client, and the
    host's ore became the shared drops while the client removed its own.
  - Blood Moon (`ebm1`): the host's Blood Moon now started the client's, and both played `Demo011_0`.
  - All four multiplayer test targets, `test_game_sites.py`, `test_layout.py`, i18n and `git diff --check`.
- **Not checked:** a Blood Moon at a natural midnight. The synthetic save's clock stays at 05:15 on the Plateau,
  so midnight never comes there. Also not checked: Molduga, Hinox, Lynel in game; a Stasis release message arriving
  before the copy's own countdown ends; Windows; three peers.
- **Not done: enemies target only their own peer's Link.** Done in the third stage above.
  [Implementation](handoff/enemies.md#enemy-sync-second-stage)
  [Verification](testing/enemies.md#enemy-sync-second-stage)
- **Harness** (ignored, local, `build/m28-bombs/`): `enemy_duo.py` (two peers, the same spawned enemy; steps
  `spawn`, `stasis:h|c`, `bomb:h|c`, `elist`, `h:`/`c:`/`b:` commands). Stasis needs the slate and rune flags
  (`IsGet_Obj_DRStone_A_01`, `IsGet_Obj_StopTimer`, `PlayerEquipItemType=3`). "Stop Time" is A, and a
  second L cancels. Aim with the right stick, because `look` does nothing while the rune is raised.

## Enemy sync, first stage (committed `29db394`, Linux)

- **Protocol is now 25** (enemy table and hit messages). Rebuild both peers. No site change, so the
  gamelib ID is unchanged (`a1809497cc783673`).
- **What syncs.** Each peer keeps its own native enemies, which every world loads from the same
  placements. The host publishes the health of the enemies it has loaded, and clients match their
  copies by family and position. A hit on any peer is reported as the health it took. The host
  subtracts it, and the other peers replay the native reaction (`SmallDamage`, `BlownOff`). A death on
  the host is a death everywhere. The host's drops, including the enemy's weapon, become its shared
  items: one horn for everyone, and the first player to take it keeps it. Clients delete their own
  copy's drops.
- **Option:** "Sync enemies" on the multiplayer page (`multiplayer_sync_enemies`, on by default,
  translated). The host's setting decides.
- **Checked on Linux** (two local peers, 30 FPS cap, god mode): host hits replayed on the client with
  health following; client hits applied on the host down to the kill; a real armed camp of four Red
  Bokoblins matched and killed, with swords, shield, bows, horns and a fang shared and the client's own
  removed; the client picked up the host's horn and sword and the host's copies went away; the
  option off on the host. All multiplayer tests (new enemy codec and routing tests), sites, layout,
  i18n and `git diff --check` pass. No crash.
- **Not done:** enemies only fight the player in their own world. The host's enemy does not attack a
  client, and positions are not synced, so peers see the same group fight differently. No Windows
  check, no three-peer check. Bosses and Taluses are excluded. Enemies the host has not loaded stay
  unsynced.
- **Also changed:** a remote Link waits at most 5 s for a local event to end before it is created. The
  Slate tutorial can wait for input indefinitely, and the remote Links never appeared in `en5`.
- **Next:** Windows and three peers. Then make enemies react to every player and converge positions
  (see [next work](NEXT.md#enemy-sync-follow-up)).
  [Implementation](handoff/enemies.md#enemy-sync-first-stage)
  [Verification](testing/enemies.md#enemy-sync-first-stage)
- **Harness additions** (ignored, local, `build/m28-bombs/`): `probe_enemy.py` (one peer, a spawned
  enemy, `dump:`, `watch:<offset>` for a gdb write watchpoint, `gdb` for the message logger
  `gdbmsg.py`), `gdbwatch.py`. Fixture: `fx edump <tag>`, `fx ehp <n>`, `fx eplay <state>`,
  `fx units`, `fx elist`, `fx ekill <id>` (health 0 on that peer), and logs of the spawned enemy's
  states and health. `peers.py` takes `GOD=1` (god mode) and `INI_<PEER>` (extra ini lines,
  `;`-separated). Clear the Slate tutorial with `s:12 h:press,minus,4 s:2.5 h:press,b,4 s:2.5
  h:press,b,4 s:3`, twice after the first teleport. The armed camp nearest the Plateau spawn is at
  (-1436, 194, 1600); `h:hold,zl` locks on before swinging.

## Cryonis pillars and chest openings (committed `13505ac`, Linux)

- **Protocol is now 24.** Ten new chest actions, and a pillar break claim in the item flags. Three
  new sites in their own optional group, so **regenerate** (`make gen`) and rebuild both peers. The
  gamelib ID is now `a1809497cc783673` (341 sites).
- **Cryonis pillars.** The owner reads its pillars from the native Cryonis manager and publishes them
  as released items (`Obj_IceMakerBlock` joined the item catalog). Receivers spawn the stock pillar
  where it rose, so it has the native rise, collision and shatter. A peer's pillar does not count
  toward the receiver's three.
  - A pillar the owner breaks (Cryonis on it, a fourth pillar, a blast) is published as `exploded`
    for 1 s, and receivers break their copy through the native break call. A copy that is already
    breaking from the same blast is left to finish.
  - A pillar that breaks on a receiver (its own Cryonis or a blast) stays gone there. For 1 s the
    receiver publishes a claim (`carried_for` = owner + 1 with `exploded`), and the owner breaks the
    original. Everyone else then follows the owner.
  - Sword hits do not break pillars, natively either: the host swung four times at its own pillar
    and it stayed.
- **Chest openings.** The four native chest states are mapped: lid open (`ChestOpen`), the Slate
  variant used by shrine chests (`ChestOpenSlate`), the kick from the side or back with trousers on
  (`ChestKick`), and the barefoot kick where Link grabs his foot (`ChestKickHurt`). Each has
  crouched FootL/FootR clips, picked by the base clip like the glide leans. Once the clip ends, the
  state stays while the base clip becomes the wait, so the sender keeps the clip the state started
  with (`local_chest`). Without that, a crouched Link stood up and replayed the standing open.
  Phase sync uses the clip lengths (44, 65 and 62 frames).
- **Fixed during the checks (2026-12-02):** a crouched chest opening no longer stands up and replays the
  standing clip on other players (`local_chest`). A pillar copy already shattering from the same blast
  is no longer deleted mid-shatter (`forget_actor`). A peer's pillar copy now logs why it was removed.
- **Checked on Linux** (2026-12-01/02, gamelib `a1809497cc783673`, 30 FPS cap, 50% scale):
  `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`, `test_layout.py`,
  `git diff --check`.
  - Cryonis (two peers `ice2`…`ice6`, three peers `ice7`…`ice12`):
    - A real cast on the Plateau pond (host on a pillar, L held, A) made a pillar that the client
      and the third peer showed within 2 cm.
    - Collision: the client stood on the host's pillar (y 206.2 over water at 202.7) and fell in
      when the host broke it. The copy played the native shatter.
    - The client's Cryonis broke the host's pillar, and the host broke its original in the same
      second.
    - The client's Remote Bomb broke both of the host's pillars. The client claimed both, the host
      broke both, and the third peer broke its copies from the host's break (`ice12`).
  - Chests (`chest1`…`chest14`, `play1`):
    - Front `ChestOpen`, side and back `ChestKickHurt` barefoot, `ChestKick` with Hylian trousers,
      `ChestOpenSlate` in Dungeon000, crouched `ChestOpenCrouchLeft` and
      `ChestPunchHurtCrouchLeft`. The client held the crouched punch for the whole 11 s state
      (the fix).
    - Poses by eye: `fx play` forced each clip on a settled proxy in daylight. The open, the kick
      and the sitting foot grab, the crouched open and the cast all posed correctly.
- **Follow-up fixes (2026-12-02, uncommitted, Linux).** No protocol or site change, so the gamelib ID
  stays `a1809497cc783673`. Rebuild both peers.
  - **T-pose on a new remote Link: fixed.** A local event (`framepace_in_event`) or the pause menu
    stops actors before their first animation update, so a proxy created then stood in its bind pose
    until the event ended. Remote Links are no longer created during a local event or pause; one that
    already exists stays. Reproduced on the first try (`tpose1`): the client opened a chest, the
    `Demo318_0` Slate tutorial started, the host teleported next to it, and the new proxy's frame
    stayed at 0 in a T-pose. With the fix (`tpose2`) the proxy appeared after the tutorial, posed and
    animating. Existing proxies still freeze in their last pose during a local event (frame held at
    12 through `Demo000_0`), like native actors.
  - **Pillar copy that vanished after a blast: cause found and fixed.** When the owner marked a pillar
    or bomb as broken, that sample published an empty slot, and the `exploded` pose began only with
    the next sample. A receiver that played the empty sample deleted its copy without the shatter.
    `push2` caught it ("removed (out of range)"). `mark_exploded` now publishes the break in the same
    sample. Afterwards the copies shattered: `push3`, and three peers in `blast1`, where the third
    peer broke both copies from the owner's break. The removals that were still silent (a copy never
    active, a failed creation) now log too.
  - **Pushed pillars: receivers follow.** Once a copy has shown, it is moved to the owner's pose when
    the two differ by more than 5 cm (`ice_follow_m`; samples differ by about 2 cm). The check uses the
    copy's real position, because a receiver's own copy of the rising pillar pushes it too. In `push4`
    the owner's pillar rose from y 202.26 to 202.64. The client moved its copy four times during the
    push, ended at 202.67 and was not moved again. The client stood on it (y 206.67) and fell when the
    host broke it.
  - **Crouched FootR and crouched Slate: confirmed in play.** A 14-frame crouch-walk from the FootL
    crouch stops on `Squat_Wait_FootR`. The client played `ChestOpenCrouchRight` (iron chest, `crouch4`,
    `crouch6`; Plateau chest 2 from the front, `crouch10`), `ChestOpenSlateCrouchLeft` and
    `ChestOpenSlateCrouchRight` (Dungeon000, `crouch1`, `crouch7`), and `ChestPunchHurtCrouchRight`
    (chest 2 from the side, barefoot, `crouch11`). Each was held until the native `SquatWait`. The poses
    were not seen: the client's camera never framed the host, and `fx play` is now replaced by the
    idle sync within a frame.
  - **Crouched turn before a chest: fixed.** The chest event turns Link toward the chest in `DemoTurn`
    while his base clip stays a squat (`Squat_Wait_Foot*`, `Demo_Turn_SquatFoot0_45LR`). That state
    fell back to `Idle`, so a crouched remote Link stood up for about 0.2 s before the crouched
    opening. A `DemoTurn` with a squat clip now plays `CrouchIdle` (`crouch12`: `CrouchIdle`,
    `ChestPunchHurtCrouchRight`, `CrouchIdle`).
  - **Crash after a long teleport: not reproduced, analysed.** In `chest7` the host died in
    `f_7000c42ffc` at `stur w9, [x29, #-8]` (`0x7000c43124`) after `f_700112c420` returned. `x29` was
    `0x3d4ccccd3ffffaf0`: the right low half, with the upper half replaced by the float 0.05.
    `f_700112c420` saved `x29` at `0x723ffffa80`, so something wrote 0.05f to `0x723ffffa84`, a live
    stack slot on the main thread, during that call. The presence tick's scratch space is below its own
    `sp`, so it cannot reach that slot. The crash came during the harness's `goto`/`look` right after a
    245 m teleport while the host was climbing. The camera cells those commands write only accept an
    eye and target near Link, and the pitch they write was 10.0, not 0.05. Cause unknown. Not seen in
    the 20 runs of this follow-up.
- **Checked on Linux** (follow-up, same setup): `test-multiplayer`, `-animations`, `-direct`,
  `-webrtc`, `test_game_sites.py`, `test_layout.py`, `git diff --check`; the gameplay runs above. No
  crash or fatal line in them.
- **Not checked / open:** Windows. The crouched right-foot and Slate poses by eye. The `chest7` crash.
- **Next:** Windows build and a Windows two-peer check of both features and the follow-up fixes.
  [Implementation](handoff/equipment.md#cryonis-pillars)
  [Chest implementation](handoff/playback.md#chest-openings)
  [Verification](testing/equipment.md#cryonis-pillars)
  [Chest verification](testing/playback.md#chest-openings)
- **Harness additions** (ignored, local, `build/m28-bombs/`): `ice_duo.py` (anim_duo steps plus
  `go:<h|c>,x,y,z,tx,tz`, `hice:<dx>,<dz>`, `conice`, `cswing`/`hswing:<yaw>` (`SWALK` frames),
  `view:x,z`, `probe:x,z;...`, `hcrouch`, `dismiss`, `t:` commands for a third peer with `THIRD=1`,
  `hfootr` (crouch-walks the host in short steps until its crouch wait is `Squat_Wait_FootR`; 14 frames
  from the FootL crouch does it), and `CFLAGS` for the client's flags). `chest_run2.sh <run> <save> <tag> "<hx,hz,crouch> ..."` opens
  Plateau chests 2, 3 and the iron chest. Fixture: `fx ice <dx> <dz>` (native creation at world
  offsets, without the water check; on land the pillar breaks within seconds), `fx icebreak <i>`,
  `fx icelist`, and `fx play <state>` (forces a state on every shown proxy).
  - Places: the Plateau pond around (-892, 202.7, 1883); chests at (-1366.2, 222.9, 1498.4),
    (-1434.5, 292.3, 1734.0, against a wall at the back), (-1157.0, 237.1, 1324.0, front faces -x), and
    in Dungeon000 (`WARP=9,3,-8,CDungeon/Dungeon000`, cramped, the camera hits walls).
  - Cryonis needs `PlayerEquipItemType=4` and L held, or the manager has no pillar ready (`fx rune`
    is overwritten every frame). `Guide_PadMenu=1` starts a Slate event; leave it out.
  - The host enters a Slate tutorial event (`SheikPadLookWaist`) after its first teleport and ignores
    input. It can last 16–90 s or more; clear it with `h:press,minus,4 s:2.5 h:press,b,4 s:2.5 h:press,b,4`.
  - The fixture logs, with `SWMP_FIXTURE_REMOTE`, the local event and pause state when peer 0's proxy
    shows, then its animation frame each second for 15 s. `fx icelist` also prints each pillar copy's
    actor position. Teleporting back into the spawn area starts the
    "Take the Sheikah Slate" event, and an item-get dialog needs several A presses (`dismiss`).

## Guard hops, glide leans, held bow, rune casts, and the trail length (uncommitted, Linux)

- **Protocol is now 23** (23 new actions, trail length in the weapon-state byte). Rebuild both peers.
  No site change, so the gamelib ID is unchanged.
- **Sword-and-shield hops.** Native hops layer the guard arms (`Sword_Guard_Wait` on `ArmLR`) over the
  hop clip when a one-handed sword is drawn and a shield is equipped. The proxy played the bare hop.
  New `GuardStep*`, `GuardStepLand*` and `GuardBackJump*` states. Screenshots show the shield up through
  the hop.
- **Glide lean.** The native glide blends four lean clips by the stick, and the proxy played only
  `Float_Float`. The sender maps the strongest lean from its base clip to `GlideLeft/Right/Forward/Back`.
  The receiver played them. The actor bank now applies only to the straight glide.
- **Held bow.** The proxy used the no-arrow, one-handed clips, and the walk legs even while running.
  `BowHeld`/`BowWalk` now use `A_Pose_Bow_Wait`, and a new `BowRun` uses `Bow_Move_Run_Upper` on the run
  gait. Receiver states confirmed. Grass hid the arms, so the pose is not seen on screen yet.
- **Rune desync.** The native cast picks one of seven clips by the target's direction. The proxy always
  played the forward one, so the Slate and gear (placed from the sender's poses) drifted off the body.
  Six `RuneCast*` variants plus phase sync (31 frames). The receiver played `RuneCastRight` at the
  sender's phase. The Slate itself never appeared in this harness (its native actor stays about 25 m
  away), so the fix is not seen with a Slate.
- **Swing trail.** The native player writes a per-swing length into the trail event right after the
  emit. The alias's event kept 0. The sender now sends the length, and the receiver writes it
  (`set_blur_length`). **Not confirmed on screen:** even the native trail is hard to catch in
  screenshots at 50% scale. Check it by eye on a real two-machine run first.
- **Checked on Linux:** `test-multiplayer`, `-animations`, `-direct`, `-webrtc`, `git diff --check`,
  and six two-peer runs (`build/m28-bombs/anim8`…`anim14`). Not checked: Windows, other frame-rate caps,
  the other weapon families' hop layers, and a bow without arrows.
- **Next:** Windows build. Then look by eye at the trail, the bow arms and a cast with a real save
  (with the Slate). If the trail is still missing, compare the event's owner (`user+8`, the player in
  the native emit) and the weapon scale (`user+0x18 *= weapon+0x418`).
  [Implementation](handoff/playback.md#guard-hops-glide-leans-held-bow-rune-casts-and-the-swing-trail-length)
  [Verification](testing/playback.md#guard-hops-glide-leans-held-bow-rune-casts-and-the-swing-trail-length)
- **Harness additions** (ignored, local, `build/m28-bombs/`): `anim_duo.py` (step list, see the
  verification notes), `save_full`, `tools/aamp.py` (AAMP/`.bas` dump), fixture `fx rune <n>`,
  `SWMP_FIXTURE_BONES`, and `SWMP_FIXTURE_PHYSICS` (the armor physics dump is now off by default).
  `remote Link pack: N files` is logged at boot (313 now, and the proxy still loads).

## Remote Link runs ahead and snaps back (fix uncommitted, Linux)

- **Cause:** `800bd7b` listed the six `Slide_*_50` clips in `swmp_proxy_animation`'s root-motion table.
  Those clips have a Root bone with no curves (identity base), so `remove_root_motion` returned false and
  `in_place_animation` rejected the whole `Player_Animation` file. The log said
  `in-place locomotion resources unavailable`, and the proxy played every gait with its stock root
  motion. The skinned body ran off its actor (gear and name tag stayed at the network pose) and snapped
  back on every loop. Every harness run since `gslide1` logged it, which the slide checks missed.
- **Fix:** the slide entries are removed. The slides still play in place.
- **Checked on Linux:** `test-multiplayer`, `-animations`, `-direct`, `-webrtc` pass. `-rendezvous`
  needs `openssl` in the container. Two-peer run `grunfix`: no `unavailable` line on either peer, and
  the client played Walk/Run/Dash. Not yet seen on screen (camera faced away), not checked on Windows.
- **Check after asset changes:** grep both peers' logs for `in-place locomotion resources unavailable`.

## Held weapon on the hand, slope slides, and armor cloth coverage (uncommitted, Linux)

- **Protocol is now 22** (six new action values). Rebuild both peers. No site change, so the gamelib
  ID is unchanged.
- **Floating large sword fixed.** The weapon alias's model builds its bones from the actor matrix of the
  previous presence tick. The proxy's palette already has this frame's hand, so fast swings left the
  Windcleaver 0.1–1.9 m off the hands. A placement made during the presence tick cannot catch up. The
  skinning hook (`rt_mp_ragdoll_palette`) now records the proxy's `Weapon_R` and moves the weapon's
  bones onto it in the same frame. The proxy's palette always ran before the weapon's (200 of 200).
- **Slide mapped.** Native `Slide`/`SlideLand` now play `Slide_F_50`/`Slide_B_50`, their `_Brake_50`
  variants, and `Slide_Land_F_50`/`B_50`. The base clip picks the facing and the brake. These used to
  play Idle.
- **Armor cloth on other sets.** 317 armor packs carry cloth (`.hkcl`). The Hylian set (head and upper),
  set 014 (head, upper and lower) and the default hair built physics objects on the receiver, matching
  the native armor.
- **Cloth cost.** No measurable cost: the receiver ran at 18.9 and 20.4 FPS with cloth and 19.9 FPS
  without, at a 60 FPS cap with the peers pinned to separate cores. The receiver dropped from 60 FPS to
  8–30 FPS, with 160–200 ms frames every few seconds, whenever a remote Link was present. That happened
  with or without cloth. It is not explained yet: the remote itself, or the host sharing the laptop GPU.
- **Checked on Linux** (BOTW 1.9.0, RTX 4050, 30 and 60 FPS caps, two local peers): the four
  multiplayer tests (new slide cases), `test_game_sites.py`, `test_layout.py`, `git diff --check`.
  Before/after Windcleaver S1/SF screenshots: the sword left the hand in the SF frame without the fix and
  stayed on it with the fix. The final build replayed the Windcleaver, Traveler's Sword and Traveler's
  Spear: every weapon palette was corrected (400 of 400 each, none skipped, moves up to 1.85 m), and the
  spear and sword stayed in hand in screenshots.
- **Three peers** (Windcleaver host, spear client, sword third, both swinging at once): every peer
  spawned both remotes with their weapons and armor. The hook corrected 300, 400 and 600 palettes with
  none skipped (the third had two armed remotes). No crash.
- **Slides in play** (Kakariko bank): forward (`Slide_F_0` → `SlideForward`, `SlideLandForward`) and
  backward (`Slide_B_50` → `SlideBack`, `Slide_Land_B_50` → `SlideLandBack`, with a screenshot of the
  backward skid).
- **Not checked:** Windows. Braking in play: the bank is too shallow, and holding the stick makes Link
  walk off instead of braking. Brake is covered by the unit tests only.
- **Next:** Windows build and a two-peer check of the hand fix and slides. Find the cause of the
  receiver's stalls while a remote is present (profile one peer with the other on another machine).
  Then the remaining large-sword attacks (`Lsword_Attack_Dash`, jump, `_Advance`, `Ninja`).
  [Implementation](handoff/playback.md#held-weapon-on-the-hand-slope-slides-and-armor-cloth-coverage)
  [Verification](testing/playback.md#held-weapon-on-the-hand-slope-slides-and-armor-cloth-coverage)
- **Harness additions** (ignored, local, `build/m28-bombs/`): `gear_duo.py` takes `HAND=1` (sender
  `[hand]` and receiver `[rhand]` weapon-to-hand gaps), `NOFIX=1` (needs a temporary runtime switch; the
  switch is removed), `NOCLOTH=1` (same), and a `drop x,y,z` step that films a landing. `peers.py` pins a
  peer with `PIN_HOST`/`PIN_CLIENT` (taskset CPU lists). Saves `save_hylian`, `save_set14`, `save_bare`.
  Kakariko slide: `OBS=1836.5,996.5 gear_duo.py goto 1831.0,218,999.5 face drop 1831.3,222,1001.8`.
  `backdrop x,y,z dx dz bx bz` turns the host with the stick first: `0 1` (uphill there) gives `Slide_B`.
  `gear_trio.py` runs three armed peers (`Peer(save=...)` per peer). `handrun.sh` replays the three
  weapon families. `fixture/mkpatched.sh` adds a `[handfix]` counter (corrected, skipped, largest move)
  to the patched copy only.
  The `gpin_*2` runs never connected; check `remote animation` lines before trusting a cost run.

## Slope gaits, large-sword charges, swing trails, and armor cloth (committed `4eadf86`, Linux)

- **Protocol is now 21** (trail bit in the weapon-state byte, new action values). Rebuild both peers.
  There is no site change, so the gamelib ID is unchanged.
- **Slopes:** the sender picks `WalkUp`/`WalkDown`, `RunUp`/`RunDown` or `DashUp`/`DashDown` (native
  `*_Slope_U45`/`D45`, `Nml_Move_Dash_U45`/`D45`) above about 18° of grade and leaves them below about
  12°.
- **Large swords:** the Windcleaver (and Eightfold Longblade) holds a katana-style charge rather than
  spinning. Its `CutChargeWait` used to play Idle on the receiver, and the release played the spin
  finisher. The base clip now selects the katana or fan (Korok Leaf) windup, hold and release, or the
  stamina-out stagger after a spin. These use the tight melee phase correction.
- **Swing trail:** the sender reports the player's `Blur_Default` handle (`GameROMPlayer+0x780`).
  Melee weapon aliases now carry the weapon's own ELink user (in `ActorInfo` and the actor link), and
  the receiver emits the trail on the alias while the flag is set. This covers every melee weapon's
  own trail, including special ones that use a different blur asset.
- **Armor cloth:** armor aliases copy the native armor's cloth and support-bone physics and use the
  `MapConstActive` profile. Without that profile the game built no physics object. On the receiver,
  the Cap of Twilight streams behind a running remote Link.
- **Checked on Linux** (BOTW 1.9.0, RTX 4050, 30 FPS, two local peers): unit and protocol tests, the
  four multiplayer targets, `test_game_sites.py`, `test_layout.py`, and `git diff --check`. Sender
  traces and receiver logs confirmed the new actions, trail events and physics objects. Screenshots
  show the katana hold, the trail on a Traveler's Sword, and the cap cloth.
- **Not checked:** Windows, other frame-rate caps, three peers, Korok Leaf, a clean screenshot of a
  slope gait (the Kakariko test spot is beside water), and the cost of more cloth actors.
- **Found:** the floating Windcleaver and the `Slide` gap, both fixed in the entry above.
  [Implementation](handoff/playback.md#slope-gaits-large-sword-charge-styles-swing-trails-and-armor-cloth)
  [Verification](testing/playback.md#slope-gaits-large-sword-charge-styles-swing-trails-and-armor-cloth)
- **Harness additions** (ignored, local, `build/m28-bombs/`): `tools/mksave_gear.py` (a save with pouch
  items, e.g. `Weapon_Lsword_074:3000:1 Armor_210_Head:0:1`), `save_gear/`, `save_sword/`, `gear_duo.py`,
  `grade.py`, `slopefind.py`, `gdbblur.py`, and `pc/` (a pack-size check). The fixture
  (`fixture/presence_fixture.c`) gained `SWMP_FIXTURE_TRACE` and `SWMP_FIXTURE_REMOTE` logging.
  Close the first-run "Change Weapon" tip with B before acting. The observer camera needs a yaw offset
  (`YAWOFF`) or its own Link hides the remote one.

## Remote Bomb rune

- **Native blue blast on receivers (uncommitted, Linux):**
  - Receivers now play the native blue sphere at the owner's blast point. It replaces the
    `BombAppear` stand-in. Damage and knockback still come from the `Explode` bullet.
  - Cause: the sphere is `Chemical_Explosion` on the stock bomb's own ELink user (`Bomb`, or
    `Bomb2` for Lv2, which has the same assets). The game emits it with the same `searchAndEmit`
    that multiplayer already called. Its assets have `Matrix` 0, so the event gets its emitter
    matrix from whoever emitted it. The native chemical manager then calls `0x700159f8a8` with the
    handle and a 3x4 matrix. That function writes the
    matrix to `event+0xc0`, unit scale to `+0xb4`, and `event+0x180 |= 8`. Without that call the
    emitters stayed at the origin with zero scale, which is why the last session saw nothing.
  - New site `mp_effect_matrix` in its own optional group (`tools/game_sites.py`,
    `runtime/game_sites.h`). `play_bomb_blast` (`runtime/multiplayer_presence.c`) emits the key,
    places it at the blast point, and hides the bomb model (`+0x518 |= 0x20`) as native
    `BombExplode` does. The stock bomb stays for 0.7 s, close to the native deletion, then it is
    released.
  - If the receiver still had the in-hand alias, it requests a stock bomb at the blast point and
    plays the blast once that bomb is ready.
  - Protocol is still 20. The new site changes the gamelib ID, so regenerate (`make gen`) and
    rebuild on both peers.
- **Committed earlier** (`dbf6e3e`, `e103e2f`):
  - Bomb creation, carry, throw and put-down playback for round and cube bombs.
  - Peers see an alias in the owner's hands, then the stock `RemoteBomb*` following the owner.
  - Each receiver gets the `Explode` bullet for damage.
  - Peers can carry each other's bombs, and the owner publishes the claim pose while a peer holds
    its bomb.
- **Checked on Linux** (BOTW 1.9.0, Fedora 45, RTX 4050 Laptop with driver 620.73.04, gamelib
  `1c66827b18bd503a`):
  - Two local peers through the new fixture. The client saw the full sphere for a thrown round
    bomb, a thrown cube, and a round bomb detonated about 0.7 s after the throw. The host's own
    blast looked the same as before.
  - Frame-rate caps of 30 and 60 FPS (frame_rate setting). Two peers on one laptop measured
    27–60 FPS.
  - Three peers at a 30 FPS cap (measured 14–30 FPS) with the Lv2 runes
    (`build/m28-bombs/trio.py`):
    - Both receivers saw the sphere for the host's thrown `RemoteBomb2` and logged the same blast
      point. A blast from the client's bomb also reached the host and the third peer.
    - The client picked up the host's `RemoteBombCube2`, and the host detonated it in the client's
      hands. The client and the third peer saw the sphere at the client's hands (about 1.8 m up).
      The client took damage and was knocked down. After recovering, it made, threw and detonated a
      bomb of its own, and the other two logged that blast. No crash or fatal line in any log.
  - The four multiplayer test targets, `test_game_sites.py`, `test_layout.py` and
    `git diff --check` passed.
  [Verification](testing/equipment.md#native-blast-on-receivers)
- **Not checked:**
  - The alias fallback. The game offers no Detonate while a bomb is held, and in every run the
    receiver already had the stock bomb.
  - The Windows build.
  - Receiver sound, which is last priority.
  - The owner's view of its bomb while a peer holds it (only the glow trail).
- **Next:** Windows build and a Windows two-peer check of the blast. After that, the owner's view of
  a carried bomb. Sound comes last.
  [Implementation](handoff/equipment.md#remote-bomb-rune)
- **Linux harness** (ignored, local) in `build/m28-bombs/`:
  - `container/`: Fedora 45 build image (`podman build -t localhost/swmp-fedora:45 container`) and
    `sw.sh`, which runs a command in it with the repo and game folder mounted. The host has no
    compiler, but it has the runtime libraries, so the binaries run on the host.
  - `extracted/` in the repo links to `~/Documents/botw/01007EF00011E000` (exefs, romfs, and the
    DLC as `aoc1`/`aoc2`).
  - `save_0/` is a synthetic default-valued save built by `tools/mksave.py` from the game's own
    flag table, including `option.sav`, which the title needs for Continue.
    `SAVAGEWIND_TEST_WARP=plateau` and `SAVAGEWIND_TEST_FLAGS` give Link the plateau and the bomb
    runes.
  - `fixture/`: `build.sh` (run in the container) links `fixture/savagewind-fixture` with control
    commands `mp host|join|copy|paste|start|status` (a file clipboard) and
    `fx held|heldm|player|spawn`.
  - `peers.py`, `duo.py` (steps `throw`, `quick`, `inhand`, `wait`; `RUN`, `FPS`, `SHAPE`
    environment variables) drive peers over `SAVAGEWIND_CONTROL`. The boot helper closes the
    first-run DLC page with B before Continue.
  - `trio.py` runs three peers (`N=2` for two). Steps are `throw`, `carry` and `wait`. `carry` has
    the host put a bomb down, moves the client onto the host with `goto` and presses A until the
    client log shows `carrying peer`. The host then detonates, and the client makes its own bomb
    after `RECOVER` seconds (default 8). `LV2=1` adds the Lv2 flags (`IsGet_Obj_RemoteBombLv2`,
    `IsGet_Obj_RemoteBomb2`, `IsGet_Obj_RemoteBombCube2`). Use `SHAPE=1` (cube) for `carry`,
    because a put-down round bomb rolls about 15 m downhill from the spawn. The host's knockback
    can start the plateau overlook cutscene (`SDemo_D-6`), which the synthetic save has not seen.
  - `gdbtrace*.py` attach gdb to a peer and break on guest functions (`f_<address>` symbols in
    `swgame.so`, Cpu pointer in `$rdi`). `tools/` holds the ELink DB, SARC and disassembly
    helpers.
- **Older Windows harness** (ignored, local) in `build/m27-bombs/`, on the Windows machine:
  - `fixture/` extends the m26 fixture with `mp_fixture spawn <actor> <ahead> <up>`, `anim`,
    `effect`, `ai <child>` (1.9.0 address), `invite` for a third peer, and logs of proxy clips,
    bomb poses and claim following. Build with `fixture/build.sh` and `make-n.txt` from `mkn.sh`.
    Run both from MSYS2 bash with `MSYSTEM=UCRT64`. A dry run from Git Bash rewrites
    `build/windows-local/runtime_config` and forces a full rebuild.
  - `trio.py` runs two or three peers: `--fps N`, `--peers 2|3`, `--flags side=Flag=V,...`. It sets
    the rune flags through `SAVAGEWIND_TEST_FLAGS`, so no patched save is needed. Lv2 adds
    `IsGet_Obj_RemoteBombLv2=1,IsGet_Obj_RemoteBombCube2=1`.
  - Routes: `route_trio.py` (cube, cube carry, round carry), `route_round.py`, `route_lv2.py`.
    Round bombs roll downhill on the plateau, so the carry step walks to the bomb's logged position.
    Wait about 14 s between detonations for the rune to recharge.

## Battle stance, Slate and scope walking, crouched whistle, held weapon, and bow torso (uncommitted)

- **Done in the working tree, not committed:**
  - Post-attack battle stance and its return for swords, two-handed weapons and spears, and the
    bow's return.
  - Crouched and crouch-walking whistle layered over the squat.
  - Raised rune (Cryonis, Stasis, amiibo) walk and run, Magnesis walk.
  - Scope idle and four-way walk with the Slate held in both hands.
  - A held weapon placed on the remote Link's own `Weapon_R` bone.
  - Continuous bow-aim torso pitch through the palette hook.
  - Arm masks fixed for the older layers (walking aim, held bow, walking whistle, torch). The
    `SpineHalf` group they used leaves the arms out.
- **Protocol is now 19,** so both peers need this build. Identical proxy AS states share one file
  because the actor pack fails above about 206 files.
- **Checked:**
  - The four multiplayer tests, the Windows build, and native probes.
  - Two-peer captures of: the weapon in hand through a swing, the battle stance, the crouched and
    walking whistles, the scope standing and sidestepping, walking aim arms, and aim pitch at
    0°/±35°/60°.
  - Rune, Magnesis and aim used a test-only sender override. The test save has no runes and no
    equipped bow.
- **Next:**
  - Check the camera rune (assumed to use `ItemScopeReady`) with a save that has runes.
  - Check the torch walk, and the bow and arrow models against the turned torso, with a save that
    has a bow and arrows equipped.
  - Then commit.
  [Implementation](handoff/playback.md#battle-stance-layered-upper-body-states-held-weapon-and-bow-torso)
  [Verification](testing/playback.md#battle-stance-layered-upper-body-states-held-weapon-and-bow-torso)
- **Test harness** (ignored, local) in `build/m26-animation/`:
  - `fixture/` patches `mp_fixture` (host, join, copy, paste, leave, status, and
    `force <idle> <walk> [pitch]`) and a file clipboard into a separate exe.
  - `fixture/build.sh` takes the make commands from `mkn.sh`.
  - `duo.py` runs two hidden peers with an observer framing (`frame('front'|'side')`).
  - `live.py` probes native AS states and clips.
  - `clips.py`, `bones.py` and `root.py` read the player's own `Player_Animation.sbfres`.

## Rebase onto Savage Wind 0.7.0-beta.1

- Branch `multiplayer/0.7.0-beta.1` is based on upstream `v0.7.0-beta.1`. It holds the fork's work through
  `6cc44c5` in one rebase commit.
- Upstream files reach multiplayer only through `runtime/ext.h` (`RtExt`). The remote Link files, host weather,
  settings, overlay and F1 page now live in multiplayer's own files.
- Multiplayer is an F1 menu page in the 0.7.0 style. The game's System > Options button opens the F1 menu.
- The Linux app built in `localhost/savagewind-multiplayer-build:amd64`. The multiplayer core, animation,
  WebRTC and direct tests passed, as did `test_game_sites.py`, `test_layout.py` and `i18n_check.py`.
  The Windows build and gameplay are not checked yet.
  [Rebase notes and next steps](handoff/rebase-0.7.0.md)

## Peer pickups while the dropper is paused

- A peer can claim a released item while its owner stays in the inventory.
  The owner validates and retires the source actor, and its next snapshot
  withdraws the drop for the other peers.
- A repeat equipment pickup selects the new pouch entry when its equipment
  slot is empty. Multiplayer keeps the actor that native Take attaches to Link.
- Three Windows peers verified a Tree Branch and an Apple taken while the
  client stayed paused. Both drops disappeared for the observer. The host
  threw the auto-equipped branch without opening the inventory.
  [Implementation](handoff/equipment.md#paused-drop-owners-and-repeat-equipment-pickups)
  [Verification](testing/equipment.md#paused-drop-owners-and-repeat-equipment-pickups)

## Sword, club, spear, bow, and lock-on playback

- Remote Link follows the active native clip and phase for grounded sword, club,
  and spear attacks. Clubs have their own combo and finisher. The sword and spear
  charge sequences include the windup, hold, and release, including both spear
  rush thrusts. Sword charge playback takes horizontal movement from replicated
  positions, removing the duplicated lunge that caused the snap back.
- A held bow keeps its idle and walking pose outside lock-on. Unarmed lock-on
  movement plays forward, backward, and side-step gaits.
- A two-peer BOTW 1.9.0 Windows replay exercised the three melee combos,
  the charge sequences, held and aiming bow movement, and neutral lock-on.
  [Implementation](handoff/playback.md#sword-club-spear-bow-and-lock-on-playback)
  [Verification](testing/playback.md#sword-club-spear-bow-and-lock-on-playback)

## Remote player overhead indicators

- The white attention triangle and orange lock-on arrow follow the remote
  Link's head with clearance above the model. Names use the game's NPC
  attention font and a subtle shadow, with no background box.
- Two Windows peers on BOTW 1.9.0 verified standing and crouched markers,
  close-range lock-on, and the name toggle. The map name still appears when
  overhead names are disabled.
  [Implementation](handoff/m2.md#remote-player-overhead-indicators)
  [Verification](testing/m2.md#remote-player-overhead-indicators)

## Remote Link ragdolls

- Protocol 18 sends the owner's native Link bone transforms while ragdoll physics
  is active. Receivers interpolate those transforms on the existing player
  snapshot timeline and apply them to the proxy and its skinned armor. Animation
  playback resumes when the owner leaves ragdoll.
- Two Windows peers at 30 FPS replayed fatal falls in both directions and a
  survivable Bomb Arrow knockdown with recovery on the same proxy.
  [Implementation](handoff/traversal.md#remote-link-ragdolls)
  [Verification](testing/traversal.md#remote-link-ragdolls)

## Native peer drops

- Held materials remain passive. Released materials, weapons, bows, and shields
  use the stock world actor and its native Take prompt. Throws follow the owner
  through flight and then use the receiving game's local physics.
- The native Take action waits for the owner's claim grant. The owner retires
  the source actor, and the collector's game handles the pickup. Equipment keeps
  its durability and modifier.
- The first-discovery event waits for the same claim grant. The collector then
  gives the native event control of the drop actor for the item card and any
  first-weapon equip.
- Two Windows peers verified a thrown Tree Branch, a branch dropped from the
  inventory, and a held and dropped Apple. The discovery replay checked the
  Apple and Tree Branch cards and jingles, the repeat Apple's corner
  notification and short pickup sound, and the first branch's auto-equip
  followed by a return throw or an inventory drop.
  [Implementation](handoff/equipment.md#native-peer-drops)
  [Verification](testing/equipment.md#native-peer-drops)
  [Discovery verification](testing/equipment.md#first-discovery-on-a-peer-drop)

## Remote cooking, campfire, bow, torch, and Slate playback

- Remote Link plays the cooking result animations and campfire crouch transitions.
  Bow walking uses a leg gait with a separate upper-body pose. Grounded bow aim and release
  use spine-only elevation so the actor and legs stay upright.
- Protocol 16 carries the lit torch flag and the raised Slate's pose and selected rune.
  The receiver plays the native torch flame and the Slate effects for Magnesis, Stasis,
  Cryonis, and amiibo. Rune target and world effects still need replication.
- The Windows build and two-peer playback fixture passed.
  [Implementation](handoff/shield-bow.md#remote-cooking-campfire-bow-torch-and-slate-playback)
  [Verification](testing/playback.md#remote-cooking-campfire-bow-torch-and-slate-playback)

## M3 remote player actors

- Remote Link uses a native active actor profile with a Link-sized physics sensor. Each peer can
  hold ZL to lock on to another player. The overhead lobby name appears within 5 m, and
  **Show overhead player names** controls whether it appears at all.
- The player snapshot drives the actor's transform and animation. The receiving game uses its own
  Link for camera, input, and inventory. Gear and armor continue to use the existing playback path.
- Two Windows peers verified lock-on in both directions, removal on range exit and leave, and
  reacquisition after returning. Melee swings did not produce a confirmed hit or flinch. Native
  hit confirmation, reactions to peer attacks, and authoritative PvP damage are open.
  [Implementation](handoff/m2.md#m3-remote-player-actors)
  [Verification](testing/m2.md#m3-remote-player-actors)

## Host pause and the environment cycle

- The host's native clock and weather cycle continue in the inventory, map, and quick
  selector while a client is connected and the host has **Sync host time and weather**
  enabled. The clock freezes again if the host disables sync or the last client leaves
  while the menu is still open.
- Two Windows peers verified a clear-to-rain transition with the host paused at 30
  and 60 FPS. The client followed the host's time, weather, and HUD forecast.
  [Implementation](handoff/environment.md#host-pause-and-the-environment-cycle)
  [Verification](testing/environment.md#host-pause-and-the-environment-cycle)

## Native weather priority and host forecast

- The recipient's scripted, regional, and cutscene weather has priority. Other weather uses
  the host's current type through the native weather update.
- Protocol 15 carries the host's five HUD forecast entries. The client uses them where host
  weather is active and shows its native forecast during local weather restrictions. The HUD
  repaints changed entries while keeping the game's forecast scroll position.
  [Verification](testing/environment.md#native-weather-priority-and-host-forecast)

## Bow aim, shrine exit, and two-handed attacks

- Grounded bow playback uses the sampled arrow elevation through release.
- Shrine exit plays Link's elevator clip and the scripted walk outside. Grounded large-sword and
  spear playback follows the sender's phase more closely and blends weapon rotations through vertical
  poses. The large-sword charge now uses the spin clip while the player holds the attack button.
- Two Windows peers at 30 FPS checked bow aim up and down, both sides of the Oman Au Shrine exit,
  the Woodcutter's Axe swing and spin, and the Traveler's Spear combo and rush.
  [Verification](testing/playback.md#bow-aim-shrine-exit-and-two-handed-attacks)

## Minimap markers

- The normal HUD minimap shows peer-colored dots inside the native map mask. The dots follow
  AppMap rotation and zoom and use the same fresh area and phase checks as full-map markers.
- Two Windows peers on BOTW 1.9.0 at 30 FPS verified the minimap marker.
  [Verification](testing/equipment.md#minimap-markers-and-dropped-material-pickups)

## M2.5 melee and traversal equipment timing

- **Implemented** Grounded sword, two-handed weapon and spear attacks use the sender's clip phase.
  Swimming and directional wall jumps also align Link and skinned armor with the timeline of the
  sampled equipment poses. Timed one-shots begin with their matching gear pose.
  [Implementation notes](handoff/playback.md#m25-melee-and-traversal-equipment-timing)
- **Checked** Two Windows peers at 30 FPS replayed a sword combo, a rightward wall jump, swim strokes
  and a swim dash using sampled phase. The final Windows app, four multiplayer tests and a
  playback-boundary fixture passed.
  [Verification](testing/playback.md#m25-melee-and-traversal-equipment-timing)

## M2.5 exhaustion, whistle, wall slip, and shield actions

- **Implemented** Remote Link plays grounded stamina exhaustion and recovery, the horse-call whistle,
  wall slips and slip falls, and the shield-surf attack. Lock-on movement with a drawn one-handed sword
  and raised shield uses four battle gaits blended with the native sword guard arm pose.
  [Traversal notes](handoff/traversal.md#m25-exhaustion-whistle-and-wall-slip)
  [Shield notes](handoff/shield-bow.md#m25-shield-surf-attack-and-sword-guard-walk)
- **Checked** The Windows app and multiplayer selector, core, direct invite, and WebRTC loopback tests passed.
  The installed 1.9.0 archive resolved the clips, the movement blends, and the in-place root edits.
  [Verification](testing/traversal.md#m25-exhaustion-whistle-wall-slip-and-shield-actions)
- **Played** Two Windows peers at a 30 FPS cap replayed exhaustion entry and recovery, standing,
  moving and crouched whistles, rainy wall slip and slip fall, airborne shield-surf attack, and
  drawn-sword right strafe with the shield raised.

## M2.5 ledge mantle and water transitions

- **Implemented** Wall mantles use the sender's clip phase and the replicated position for the climb onto the ledge.
  Dive, resurfacing, and swim jump have separate playback clips.
  [Implementation notes](handoff/traversal.md#m25-ledge-mantle-and-water-transitions)
- **Tested** Two Windows peers replayed a wall mantle from its sampled phase at 30 and 60 FPS caps. At the 60 FPS
  cap, a fixture sent all three water actions and the receiver played the expected clips. Native activation is open.
  [Settings and evidence](testing/traversal.md#m25-ledge-mantle-and-water-transitions)

## M2.5 player names and map markers

- **Implemented** Remote Links display their lobby names above their heads. Both Multiplayer settings screens
  expose **Show overhead player names**, enabled by default. The overworld map shows a colored marker and
  name for each peer with a fresh position in the displayed area and phase, including peers beyond proxy range.
  The labels use the applied Link playback pose and the rendered world camera. Map markers use the native
  AppMap pan and zoom and the newest replicated positions.
- **Tested** Two Windows peers displayed each other's names at 30 and 60 FPS caps. A peer's map marker followed a
  position change beyond proxy range, moved with native zoom and pan, and disappeared on disconnect.
  In a 30 FPS Slate fast-travel replay, the host's map hid the client during loading and showed the marker
  at the Great Plateau Tower waypoint after arrival in the same lobby. The traveler reopened the map and
  saw the host's marker.
  [Settings and evidence](testing/m2.md#m25-player-names-and-map-markers)

## M2.5 riding and mounted combat

- **Implemented** Remote Link and his horse share one playback timeline.
  Mounted melee has clips for one-handed swords, two-handed weapons, and
  spears. Mounted bow playback includes reload, aim, release, and the
  nocked arrow.
  [Implementation notes](handoff/traversal.md#m25-riding-and-mounted-combat)
- **Tested** Two Windows peers at 30 FPS verified canter, charge and cut
  for all three melee families, forward bow draw and release, and
  cleanup when Link jumped off the horse. The app and multiplayer tests
  passed.
  [Settings and evidence](testing/traversal.md#m25-riding-and-mounted-combat)

## M2.5 running and traversal playback

- **Implemented** Remote run and sprint use the sender's gait phase to keep
  Link and his armor closer to the sampled motion of stowed gear. The proxy's
  swim dash, swim turns, wall steps and wall jumps now take movement from
  snapshots on the axes previously duplicated by the animation.
  [Implementation notes](handoff/playback.md#m25-running-and-traversal-playback)
- **Tested** Two Windows peers at 30 FPS on BOTW 1.9.0 played fast forward
  swimming, both turns, the swim dash, and upward and rightward wall jumps.
  Run and sprint also played at 30, 60, 90, and 120 FPS caps. The peers
  ran below the two highest caps. The Windows app and four multiplayer
  test targets passed.
  [Settings and evidence](testing/playback.md#m25-running-and-traversal-playback)

## M2.5 fast travel and narrow climbs

- **Implemented** Slate fast-travel departure and arrival, including the
  native blue particles and the dissolve on Link and attached gear. Remote
  Link also plays the one-handed pole hold and ladder mount, climb, wait,
  descent, and dismount animations.
  [Implementation notes](handoff/traversal.md#m25-fast-travel-and-narrow-climbs)
- **Tested** on two Windows peers at 30 FPS in BOTW 1.9.0. At Great Plateau
  Tower, the observer saw the traveler depart, reappear at the waypoint,
  and return to idle in the same lobby. Separate replays verified the
  one-handed hold at a conifer tip and alternating ladder steps in Gerudo
  Canyon. The Windows build and multiplayer tests passed.
  [Settings and evidence](testing/traversal.md#m25-fast-travel-and-narrow-climbs)

## M2.5 held materials and item releases

Checkpoint `e45852a` on `multiplayer/windows-test`, 2026-11-27.

- **Implemented** carry and release animations, up to five held material
  models, and visual playback of supported drops and throws.
  [Implementation notes](handoff/equipment.md#m25-held-materials-and-item-releases)
- **Tested** carry, far tosses, an axe drop, and spear flight on two
  Windows peers at 30 and 60 FPS. The 30 FPS runs also covered near
  drops, put-away, Boomerang drop and flight, and peer departure.
  [Settings and evidence](testing/equipment.md#m25-held-materials-and-item-releases)
- **Next** Native light and directional hit reactions, plus the remaining water and ledge cases.
  [Next work](NEXT.md)

## Matching Windows build

Both peers need matching protocol 23 builds. The local Windows app is
`build/windows-local/savagewind.exe` for BOTW 1.9.0. Its adjacent gamelib `7fabf547b7759883`
predates the `mp_effect_matrix` site, so regenerate and rebuild before the next Windows run. The
Linux build is `build/savagewind` with gamelib `1c66827b18bd503a`. The multiplayer source ID is
printed at startup and changes with the working tree.
[Build compatibility](../docs/build-windows-and-appimage.md#multiplayer-build-compatibility)

Linux gameplay and mixed-platform validation are tracked in [M7](MILESTONES.md#m7--deferred-manual-validation).
Earlier checkpoints are in the [topic index](README.md).
