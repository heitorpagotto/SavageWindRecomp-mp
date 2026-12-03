# Next multiplayer work

Continue M3 from the [current checkpoint](HANDOFF.md#m3-remote-player-actors). Trace where the game
reports an attack against a remote actor. Confirm the target identity and attack source, then use
that event to drive a visible hit reaction before adding authoritative damage.

## Remaining animation work

The table follows the owner's work order. Windows validation can run during
Appearance. The owner will validate Linux manually and report issues.

| Stage | Work still open |
| --- | --- |
| 1. Weapons | Moving and airborne throw animations, exact blends, broader projectile coverage, and special weapon effects. [Item and melee checkpoints](handoff/equipment.md#m25-held-materials-and-item-releases) |
| 2. Shield and bow | Airborne aim needs layered playback. Broaden shield coverage to surf turns and slope variants. Extend attachment checks, including the brief offset seen in backflips. [Shield and bow checkpoints](handoff/shield-bow.md), [backflip evidence](testing/traversal.md#m25-grounded-dodges) |
| 3. Traversal and reactions | Check native light and directional hits, moving-target swimming, swim and glide blends, native dive and swim-jump activation, shore pull-ups, and different ledge hand placements. [Traversal checkpoints](handoff/traversal.md) |
| 4. Playback | Extend phase and rate beyond standing jumps. Check late join and recovery under real packet loss. Add layers and transition blends where the proxy rig supports them. [Playback checkpoints](handoff/playback.md) |
| 5. Appearance | Broaden dye and masking coverage beyond the tested outfits. Check helmet variants, cloth, DLC, attachment alignment across clips, and travel. [Appearance checkpoints](handoff/appearance.md) |

## Animation and effect follow-up

- Check slope gaits, large-sword charge styles, swing trails and armor cloth on Windows and at
  60 FPS. Take a clean slope screenshot on dry ground.
- Check the held-weapon palette fix and the slide actions (protocol 22) on Windows. Find a slope steep
  enough to show the slide brake.
- Find why the receiver stalls (160–200 ms frames) while a remote Link is present. Armor cloth is not
  the cause.
- Add the remaining large-sword attacks (`Lsword_Attack_Dash`, jump, `_Advance`, `Ninja`).
  [Checkpoint](handoff/playback.md#held-weapon-on-the-hand-slope-slides-and-armor-cloth-coverage)

## Enemy sync follow-up

- Every enemy has an owner, and peers spawn a copy of a peer's ambush Yiga (protocol 32). Still open:
  - Check a real Yiga ambush and three peers in a real session.
  - Enemies now match by map placement, and a kill made while the host was away is removed there (protocol 33).
    Still to check: a kill the host missed because it was in another area for the dead entry's 3 s, whether the
    removed enemy's carried weapons stay behind, and a Blood Moon with a killed placement listed.
    [Checkpoint](handoff/enemies.md#enemies-matched-by-placement)
  - Yiga don't follow position (they fight their own player only).
  [Checkpoint](handoff/enemies.md#enemy-owners-and-spawned-yiga)

- Enemy ranks follow the host (protocol 31, `mp_level_points`). Check them with three peers, and check enemy weapon
  modifiers.

- Enemies go after the nearest player that their own copy fights, follow the copy that fights its own player, and
  replay its attacks. Molduga follows the lowest peer whose copy hunts (third to sixth stages, protocol 28). Still
  open:
  - Molduga: a follower can lunge at its own player once the leader's hunt ends (`mold12`). The host's 80 m scan
    radius drops a Molduga that knocked the host far away (a client may own it now; not rechecked).
  - Stone Taluses stay asleep for a remote player (`et23`). Find their wake-up path, and check Hinox.
  - Look at the follow slide and the replayed attacks by eye. Attacks more than 6 m from the leader aren't replayed
    (`lyn4`).
  - Watch for side effects of proxies counting as "Player" in the profile check (NPCs, Guardian lasers).
- Check a Blood Moon at a natural midnight off the Plateau (the synthetic save's clock stays at 05:15).
- Check all six stages (protocol 28) on Windows and under real packet loss.
- Share weapons knocked out of an enemy's hand before it dies.
  [Checkpoint](handoff/enemies.md#enemy-sync-sixth-stage)

## PvP and arrow follow-up

- PvP (protocol 30) is checked with two and three peers at 30 and 60 FPS. That covers swings, elemental blades,
  arrows, rods, splash, armor, the spark and hit stop, and Wizzrobe bullet rejection. Still open:
  - Food defense on PvP damage (find where the defense buff is kept), and grass fire spreading on the target's game.
  - A rod burst beside a player, staged against a wall.
  - A frozen remote Link shows glints, not the white body (a material change).
  - Collect Ancient Arrows too, and look at the glide bank by eye.
- Check PvP and arrow sync on Windows and under packet loss.
  [Checkpoint](handoff/pvp.md#pvp-follow-up-2)

## Cryonis and chest follow-up

- Build and check both on Windows (two peers), including the follow-up fixes (proxy creation
  deferred during local events, pillar pushes, the break in the marking sample, crouched `DemoTurn`).
- Look at the crouched right-foot and Slate chest poses by eye. Their states synced in play, but the
  camera never framed the host, and `fx play` is now overridden by the idle sync within a frame.
- If the `chest7` crash (`f_7000c42ffc`, a frame pointer whose upper half became 0.05f) comes back,
  note what ran just before it. See the crash notes in the handoff.
  [Checkpoint](handoff/equipment.md#cryonis-pillars)

## Remote Bomb follow-up

- Check the receiver's native blast (uncommitted) on Windows. On Linux it passed with two and
  three peers, Lv2 bombs, and a bomb exploding in the receiver's hands.
- Draw the owner's own bomb while a peer holds it (only its glow trail shows).
- Check the receiver explosion sound last.
  [Bomb checkpoint](handoff/equipment.md#remote-bomb-rune)

## Other open work

- For environment sync, verify mixed game progression and native Linux and mixed-platform
  behavior.
  [Environment notes](handoff/environment.md), [environment tests](testing/environment.md)
- Verify player indicators on Linux. The Windows Slate fast-travel result is in the
  [player indicator test record](testing/m2.md#m25-player-names-and-map-markers).
  [M2.5 acceptance criteria](MILESTONES.md#m25--time-weather-and-full-link-synchronization)
- M7 tracks the deferred M2 manual tests.
  [Acceptance criteria](MILESTONES.md#m7--deferred-manual-validation), [M2 evidence](testing/m2.md#m2-acceptance-follow-up)
- M3 covers authoritative enemy positions, health, targeting, attacks, and reactions to every player,
  plus networked damage and PvP. [M3 acceptance criteria](MILESTONES.md#m3--combat-enemies-and-pvp)
- For distribution and the unresolved host direction, see the
  [dependency findings](DIRECT_MULTIPLAYER_HANDOFF.md#security-findings) and
  [build compatibility notes](handoff/builds.md).
