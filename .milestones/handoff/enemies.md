# Enemies


## Enemy sync, first stage

- **Design.** Every peer keeps its own native enemies (map placements load the same group in each
  world), so each copy fights the player in front of it with its native AI. Multiplayer shares their
  state on top of that:
  - The host numbers the enemies it has loaded within 80 m and publishes up to 32 of them, nearest
    first, every 100 ms (`SWMP_MSG_ACTOR_HEALTH` on the state channel): ID, family, position, yaw,
    health and a dead flag. A dead enemy stays listed for 3 s.
  - A client matches each of its own copies to a host entry of the same family within 6 m. It never
    raises a copy's health and lowers it to the host's. Health 0 plays the native death.
  - A hit on a peer's own copy is reported by the health it took (`SWMP_MSG_DAMAGE_REQUEST` to the
    host). The host subtracts it from its enemy and tells the other clients (`SWMP_MSG_DAMAGE_APPLIED`).
    The host's own hits go to every client the same way. The peers that did not land the hit replay the
    native reaction it played: `SmallDamage` or `BlownOff`.
  - A blast plays natively on every peer (Remote Bombs), so a client does not report damage within
    1.5 s of its own or a peer's blast. The host's copy counts it once.
  - Drops follow the host. For 8 s after a death, item and weapon actors that appear near the body are
    drops. So is a weapon already within 2.5 m, which is the enemy's own. The host publishes them as
    its shared items (the existing native pickups, first take wins). A client deletes the ones its own
    copy dropped and shows the host's.
- **Native facts (1.9.0).**
  - Health is a signed int at actor `+0x848`, read and written directly. It matched the native values
    for Bokoblin (13, 72), Moblin, Lizalfos, Chuchu, Keese, Octorok, Lynel (2000), Hinox (600),
    Wizzrobe, Guardian Scout and Yiga. Writing 0 plays the native death and drops.
  - Native damage is applied by the enemy in its own update (`0x7000b952b8`, an AI damage action), not
    by the attacker. Sword hits do not go through the actor messenger (`0x700140409c`).
  - Enemies report their state on AS layer 0, slot 0 (`Notice`, `Run`, `SmallDamage`, `BlownOff`,
    `DownWait`, `Die`). Playing `SmallDamage` or `BlownOff` on an unhit enemy shows the flinch or the
    stagger pose (without the knockback), and the AI then carries on.
  - Every actor's process unit is in one native list: links at `+0x10`, allocation ID at `+0x40`,
    actor at `+0x48` (`each_actor` walks it from Link's unit, about 4100 entries).
- **Family.** The name up to its second underscore (`Enemy_Bokoblin`), so a peer whose save ranks a
  placement differently still matches. Bosses (`SiteBoss`, `Ganon`, `Sandworm`) and Taluses
  (`Enemy_Golem` except `Golem_Little`) are left unsynced.
- **Option.** "Sync enemies" (`multiplayer_sync_enemies`, on by default) on the multiplayer page. The
  host's setting decides whether a table is sent. A client with it off ignores the table and reports
  nothing.
- **Protocol 25.** The enemy table and the hit message. Both peers need the new build. No site change.
- **Not done:** enemies on one peer do not see or attack the other players (each copy fights its own
  player), and their positions are not synced. Enemies the host has not loaded are not synced.
  A weapon knocked out of an enemy's hand before it dies is not shared. Bosses are excluded.
  [Verification](../testing/enemies.md#enemy-sync-first-stage)
