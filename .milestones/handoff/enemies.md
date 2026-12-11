# Enemies

## Enemy poses

- **Message.** `SwmpEnemyPoseTable` (`SWMP_MSG_ENEMY_POSES`, state channel, its own newest-packet slot in `webrtc.c`). Each
  peer sends up to 6 entries: (owner, id, family), position, packed rotation, two root offsets and up to 160 packed bone
  rotations. Routed like horse tables (`swmp_lobby_send_enemy_poses`, the host relays clients' tables).
- **Leader.** `update_enemy_poses` (after `update_enemy_targets`): a copy with `noticed_here`, or `hurt_at` within
  `enemy_pose_hurt_ns` (2 s), is sampled when a remote player is within 60 m.
- **Follower.** `enemy_pose_leader` picks the peer whose newest table lists the copy (the `follows` owner first). The copy
  must not be fighting or hurt here, not attacked (`enemy_melee_at` within 6 m, `enemy_ranged_at` within 40 m, 1.2 s), and
  not stopped. It gets one of `ENEMY_SHADOWS` (8) slots: its AI is held through `mp_actor_ai` (`held_actors`, shared with
  horses), `publish_matrix` (motion reset) places it and `set_posed_body` gives the hook its bones. While shadowed,
  `follow_enemy`, attack replays and peer hit reactions are skipped. `release_shadow` gives it back (logs the reason).
- **Playback.** `enemy_pose_playback` follows `horse_playback`: 8 tables per peer, played at the leader's remote Link's time,
  interpolated unless 6 m apart.
- **Held enemies (1.9.0).** A held copy's weapon actors land on its posed hand bones by themselves (the game reads the
  skeleton the hook wrote). The rigid correction then stays close to identity.
  [Verification](../testing/enemies.md#enemy-poses)


## Enemy sync follow-up 5

- **Standing copies.** `update_enemy_targets` passes `standing` for `BattleWait`, `Wait`, `Guard`, `Turn`, `GuardTurn`, `Noise` and `Cry`.
  `follow_enemy` then leaves up to `enemy_standing_slack` (3 m) alone and closes a wider gap only to that. A pending attack
  replay closes it as before. Molduga isn't affected.
- **Stuck copies.** `apart_since` starts when the gap is over 3 m and ends under it, or without a follow. After `enemy_apart_ns`
  (3 s) the copy snaps.
- **Masks.** `enemy_fooled`: a monster mask, a family it fools, and no damage from here for 10 s (`hurt_at`). Such a Link is never
  the nearest choice while a peer is engaged, and a state that starts with `Doubt` counts as doubt even with the battle bit.
- **Travelers.** A requested Yiga copy sets `enemy_spawns.traveler_pos` for 5 s. `scan_enemy` deletes the first `Npc_Assassin_*` within
  25 m, outside events.
  [Verification](../testing/enemies.md#enemy-sync-follow-up-5)


## Enemy sync follow-up 4

- **Masks.** `TrackedEnemy.fooled_by_mask` (by actor name) with `local_armor.monster_mask` turns off the settle time, so only the
  battle bit or an earlier notice counts. Other families keep 1.5 s.
- **Idle Molduga.** `follow_idle_enemy` runs for a matched copy on every update. It takes the position from the owner's table
  entry and its speed from the last two. It does nothing while this copy hunts, while a leader's notice is less than 1.5 s
  old, or when the entry hasn't moved for 1.5 s.
- **Spawned Yiga.** `spawn_name` is set only for an actor without a placement.
- **Disguised travelers.** `Npc_Assassin_003` to `_010` are placed (for example at (-868, 125, 1441)). Talking to one spawns the
  ambush in that game.
  [Verification](../testing/enemies.md#enemy-sync-follow-up-4)


## Enemy sync follow-up 3

- **Target check.** In `update_enemy_targets`, `target_valid` needs the link's unit to still hold its ID (`+0x40`) and an actor
  (`+0x48`). `rt_mp_enemy_candidate` ignores a dead link in the same way.
- **Placed weapons (1.9.0).** A weapon actor keeps its map placement at `+0x640` too, also in an enemy's hands and after it
  drops. Spawned weapons and a peer's shown items have 0.
  - `scan_drop`: the owner sends `SWMP_ENEMY_REACTION_PLACED` (only from the enemy's owner; `action` is the weapon and
    `position_mm[0]` the placement) when it starts to share one. Other peers no longer remove a placed weapon at a death.
  - `note_placed_drop` keeps 16 placements for 8 s. `scan_placed_drop` deletes the matching weapon at any distance, unless
    Link or a living enemy holds it.
- **Blocked flag (1.9.0).** The navigation object (`[actor +0x598]`) sets bit 7 of `+8` at `0x70010f511c`, when its state (`+0xc0`)
  has lasted at least 4 updates (`+0xc3`) and the goal's vtable `+0xb0` answers yes.
  [Verification](../testing/enemies.md#enemy-sync-follow-up-3)


## Enemy sync follow-up 2

- **Target status (1.9.0).** `0x70007a3758` updates the target block every frame. Its status is at `+0x7c`: 0 none, 1 lost,
  2 seen, 3 not attackable, 4 just lost. `0x70007a39fc` decides "seen": the target is in the awareness (sight `+0x260`, or
  `+0x278`), or in the view cone. `mp_enemy_sight` hooks its entry. `rt_mp_enemy_sees_target` answers yes while the copy is
  redirected to or alerted for a peer and its target is that peer's proxy. The leader's notices stop when its own copy
  loses the player, so the others lose the player up to 3 s later.
- **Blocked count (1.9.0).** Actor `+0xf4c` counts frames while bit 7 of `[actor +0x598] +8` is set, and is 0 otherwise.
  `0x7000aadd40` compares it with a limit of 60; two other checks use 240. `EnemyFindPlayer` (`0x7000840b9c`) fails at 60 if its
  target is a player and it is in `気づき` (notice) or `危険回避` (avoid danger). The root AI (`0x70008629e0`) then searches for
  other candidates, skips players and clears the target (`0x7000aa6a70`).
- **Fix.** `new_remote_target` zeroes the count when a copy gets a proxy that isn't already its target. It runs in the
  setter's hook (`rt_mp_enemy_target`), which every way of setting a target passes through.
- **Masks.** `local_armor.monster_mask`: head armor 022 (Bokoblin), 045 (Moblin), 055 (Lizalfos), 056 (Lynel), 172 (Majora).
  It only lengthens the settle time (`enemy_masked_settle_ns`), so an enemy without the battle bit can still notice.
- **AI nodes (1.9.0).** Flags at `+0x1b` (bit 0 finished, bit 1 failed), current child index at `+0x1c`, child count at `+0x28`,
  child pointers at `+0x30`.
- **Sleeping camps.** `SleepSelect` needs no hook: setting the target on a sleeping Bokoblin plays `SleepEnd` natively.
  [Verification](../testing/enemies.md#enemy-sync-follow-up-2)


## Enemy sync follow-up

- **Kill list.** `killed_placements` (512) is cleared only with the lobby, the option or a Blood Moon
  (`killed_generation`). `publish_killed_placements` puts the last 4 and a 250 ms part into
  `SwmpEnemyTable.killed` (up to 16). A list counts only from a table with this game's Blood Moon count, so a client
  now sends its own count. Dead table entries no longer add to the list.
- **Respawns.** ActorInfo's tags give every ordinary enemy `RevivalBloodyMoon`. Bees, dragons, Sky Octoroks and the
  hideout's Yiga have no such tag, so their kills aren't remembered (`revives`).
- **Arrival kills.** A listed copy is tracked from 250 m and dies after 0.5 s (`enemy_away_ns`), so that its weapons
  are loaded and can be removed as drops.
- **Perception.** `sensed_at` is the last time `enemy_senses` found Link or he hurt the copy.
  - `unseen`: alerted by a peer and not sensed here for 1.5 s. The copy keeps that peer's proxy as its target.
  - `released`: given back to Link because the peer is gone. That is no notice until it finds him.
  - `doubts`: targeted, state `Doubt`, without the battle bit (`+0x518` bit 25). A masked Link has sense level 2.
- **Sleep AI (1.9.0).** AI classes are found through a table of name CRC32 and factory. Taluses (`GolemSleepNormal`)
  and Hinoxes (`GiantSleepNormal`) share the update `0x7000a6b8c8`: in the child `睡眠` it calls the wake check
  (vtable `+0x120`) and then the wake-up (`+0x110`). `mp_enemy_sleep` answers yes for an alerted copy. After the get-up,
  the target search runs and the candidate hook offers the proxy.
- **Weapons (1.9.0).** Actor vtable `+0x310` returns the equipment: six slots of 0x18 bytes from `+8`, each with a
  process link. `0x7000aa63f0` (actor, velocity, slot, 1, 0, drop info, 0) drops one. The velocity is per 30 Hz frame
  (2 threw a sword 27 m up).
  - `SWMP_ENEMY_REACTION_DISARM`: a weapon left the hands within 1 s of damage here.
  - `SWMP_ENEMY_REACTION_TAKEN`: a knocked weapon disappeared within 3 m of Link, or he has it equipped.
  - Both name the weapon in `SwmpEnemyHit.action`. Each game's enemy can pick its own copy up again.
  [Verification](../testing/enemies.md#enemy-sync-follow-up)


## Enemies matched by placement

- **Placement (1.9.0).** `ENEMY_PLACEMENT_OFFSET` (`+0x640`): the map placement's HashId, 0 for a spawned actor. The
  map object pointer is at `+0x650`, and its `+0x10` holds the HashId too. `scan_enemy` reads it once into
  `TrackedEnemy.placement`, and the owner publishes it in `SwmpEnemyState.placement`.
- **Matching.** In `update_enemies`, an entry with a placement takes only the free copy with the same placement and
  family, at any distance. Entries without one keep the nearest copy within 6 m that also has no placement.
- **Kills.** `note_killed_placement` records a death here (`died_at`) and every dead entry in `peer_enemy_entries`
  (`killed_placements`, a ring of 128). In the claim loop, a live copy with a killed placement that is unmatched or
  owned here is deleted (`mp_presence_delete`, 2) and marked `removed` until its actor is gone. `removed` copies are
  skipped by matching, claiming, targets and the per-copy update. `clear_killed_placements` runs on the host's Blood
  Moon, a client's Blood Moon from the host, reset and leaving.
  [Verification](../testing/enemies.md#enemies-matched-by-placement)


## Enemy owners and spawned Yiga

- **Owners.** `TrackedEnemy.authority` is the peer that runs the enemy while `id` is set (`enemy_owned`).
  `update_enemies` (`runtime/multiplayer_presence.c`), in order:
  - `poll_enemy_spawns` takes spawned copies and marks them (`copy`, with the owner's ID).
  - A follower whose owner no longer lists it is unmatched.
  - Each visible entry (`peer_enemy_entries`: the host's table on a client, each client's own table on the host,
    owner in the same area, lower owners first) matches the nearest unmatched or owned copy within 6 m. Only lower
    owners count. An owned copy that matches is handed over, and a hit with the health difference (reaction NONE)
    goes to the new owner.
  - Unmatched copies are claimed: at once on the host, after `enemy_claim_ns` (1.5 s) on a client, never for a copy or
    near a pending spawn.
  - Every peer publishes its owned enemies, nearest first, through `swmp_m1_publish_enemies`. Only the host's table
    carries the Blood Moon fields.
- **Owner duties.** Only the owner applies a peer's hit (`set_enemy_health`), nets blast damage and shares drops
  (`EnemyDeath.own`). The others remove theirs.
- **Lobby.** `swmp_lobby_send_enemies` rejects entries this peer doesn't own. A client sends only to the host, with
  tick 0. The host's `enemies_packet` keeps a client's table in `client_enemies[peer]` if every entry is that
  client's, and clears it when the peer leaves. `merge_client_enemies` appends fresh client entries in turn from each
  client, up to half the slots, after cutting the host's own list.
- **Spawned Yiga.** `enemy_spawnable` lists the ambush actors. The owner sends `SWMP_ENEMY_REACTION_SPAWN` every 2 s.
  - Receivers keep 8 names (`note_enemy_spawn`, checked against the same list).
  - `update_enemy_spawns` spawns into 4 actor slots (`actor_slots_alloc`), with the yaw from the entry.
  - On ready it retains the index and releases the presence handle. It deletes a live copy (unless it's dying) when
    its entry has been gone for 2 s, or on reset or leaving.
- **Yiga targets.** `own_player_only` (any `Enemy_Assassin_`) skips the redirect, the alert and candidate hooks,
  the notice target and notices or actions. A Yiga whose battle target is a remote proxy goes to `Disappear` and is
  removed (`yiga2`, `yp1`).
  [Verification](../testing/enemies.md#enemy-owners-and-spawned-yiga)


## Enemy sync, sixth stage

- **Awareness (1.9.0).** An enemy's awareness (actor `+0x550`) keeps one table per sense at `+0x260` (sight),
  `+0x268` (Molduga's sand sense) and `+0x278`. A table holds its entry count at `+8` and an array of entry pointers
  at `+0x10` (`0x70010d907c` indexes it). An entry keeps a vtable, the sensed actor's unit at `+8`, its ID at `+0x10`,
  its position at `+0x88` and its level at `+0xa0` (2 = found). `enemy_senses` walks all three. Molduga's sense entry
  for Link lasts only while it closes in. During `SwimFast` it is gone, and two AI objects (actor `+0x1128` → `+0x1c8`,
  `+0x1130` → `+0x260`) hold the prey position instead (`fx esearch`, `mold5`).
- **Molduga leadership.** `senses_only` (names starting `Enemy_Sandworm`):
  - It reports while it sensed its player within 1.5 s, or within 6 s while its state is `SwimFast` or contains
    `Attack`.
  - It leads when no report from a lower peer is under 1.5 s old.
  - Receivers keep the lowest reporting peer as the owner: a higher peer's report doesn't replace a recent one.
  - A follower is moved level to the predicted leader position every frame (no slack, no snap). It skips the target
    choice, the alert hooks and the target setter.
- **Replayed attacks.** `SWMP_ENEMY_REACTION_ACTION` with `SwmpEnemyHit.action` (24 bytes, printable and
  NUL-terminated, only on an action). The leader sends a new layer 0 state that contains `Attack` once. A receiver
  plays it with `play_animation` when the sender is its owner, it hasn't noticed its own Link, it isn't stopped, it is
  within 6 m of the owner's last position, and it isn't already in that state.
- **Notices and follow.** Each copy keeps `notice_pos`: a notice goes out after 250 ms if the copy moved 25 cm, and
  after 1 s otherwise. Receivers keep `owner_velocity` from consecutive notices of the same peer (dropped above
  30 m/s, or when the notices are under 50 ms or over 1.5 s apart). The target is `owner_pos + owner_velocity * min(age, 0.5 s)`.
  The pull ignores height, and snaps are 2 s apart.
  [Verification](../testing/enemies.md#enemy-sync-sixth-stage)


## Enemy sync, fifth stage

- **Problem.** Every copy runs its own AI. Copies that fight the same player drift apart (dodges, backsteps,
  different attack choices). A copy that drifts near its own player notices that player natively and splits from
  the fight (`et29`).
- **Leader.** The copy whose battle target is its own game's Link leads. Its notice
  (`SWMP_ENEMY_REACTION_NOTICE`) now goes out every 250 ms (`enemy_notice_ns`) and carries its position
  (`SwmpEnemyHit.position_mm`, 12 more bytes, protocol 28). The host passes a client's notice on to the other
  clients as before. Receivers keep it as `owner_peer`, `owner_pos` and `owner_at`.
- **Follow.** In `update_enemy_targets`, a copy follows (`follow_enemy`) when all of these hold:
  - it hasn't noticed this game's Link, and its valid target unit is the leader's proxy unit;
  - the last notice is less than 1 s old;
  - it isn't stopped and isn't held by a peer's Stasis.

  It starts when the gap is over 1.5 m and stops at 1 m. Each step moves it at 4 m/s, or at the gap's size per second
  when the gap is wider (dt capped at 0.1 s), or all the way from 20 m. The step shifts the translation of the
  actor's matrix (`+0x398`) and goes through `publish_matrix` (`mp_presence_move`, reset-motion bit clear), which
  also moves the physics body. The AI keeps its own movement and velocity.
- **Molduga (1.9.0).** `Enemy_Sandworm` keeps health at `+0x848` and passes the target-block class check, but its
  target link stays empty (ID -1) while it swims at and jumps on a player. It finds its prey some other way, so
  none of the target, notice or follow logic reaches it.
- **Lynel.** A placed Lynel (with weapons) fights, and the host's copy attacked the client's proxy. Each copy picks its
  own attack (sword combo, bow, horn charge), so its gait can carry it far from the leader. A gap over 20 m snaps.
  [Verification](../testing/enemies.md#enemy-sync-fifth-stage)


## Enemy sync, fourth stage

- **Problem.** Perception is per target. An enemy's awareness (actor `+0x550`) keeps tables of sensed actors (sight
  at `+0x260`, a second sense at `+0x278`; entries of 0xb8 bytes with the actor's link, matrix `+0x58`, position
  `+0x88` and level `+0xa0`: 0, 1, 2 = found). Only this game's Link is ever sensed as a player, so a copy that a
  peer's notice set on a proxy never found it.
- **Alert action (1.9.0).** The alert action (params `IsSight` `+0x78`, `IsWorry` `+0x80`, `ForceNotice` `+0x88`,
  `TargetActor` `+0x90`, the fixed player link) reads its target's level with `0x700088d020`: the max of both tables
  for `TargetActor`, or 2 when actor flag `+0x518` bit 25 is set (battle actions set it). Its callers go on to the
  chase state (`追跡`) at level 2. `mp_enemy_alert_level` hooks the entry: for an alerted copy (`[x0+8]` in
  `enemy_alerted`) it returns 2.
- **Target search (1.9.0).** The enemy root AI's search (`0x7000862ec4`, AI object with the actor at `+8`) walks the
  candidate types (vtable `+0x1a8` count, `+0x188`/`+0x190` producers) and checks each with `0x7000868010`, a switch
  on the type. Type 0 is the player (`0x70008689a0`, vtable `+0x218`; it asks the awareness for category 1 and falls
  back to the `PlayerInfo` link). A found candidate (a process link pointer, the matrix at `+8`, the position at
  `+0x38`) goes to vtable `+0x1c8`, and `0x70008648fc` passes it to `0x7000aa6a00` and the target setter. The Lynel's
  `+0x1c8` (`0x700095ceb0`) does the same, so Lynels use the `+0xc50` block after all; they just never noticed anyone
  before. `mp_enemy_player_candidate` hooks type 0: for an alerted copy with no target, or with that peer's proxy
  already, it fills the candidate with the proxy and returns found.
- **Alerted copies.** `enemy_alerted` (actor) and `enemy_alerted_peer`, set each tick while a peer's notice holds
  (`noticed_by`, 3 s) and the copy has not noticed this game's Link. The hooks run on AI threads and read only these
  and the proxy links (`proxy_behind`, shared with `rt_mp_enemy_target`).
- **Engagement gate.** Each notice also sets `engaged_until[peer]`. The nearest-player choice skips a remote player
  whose own copy has not reported a notice within 3 s.
- **Not covered.** A sleeping Stone Talus takes the proxy as target but does not wake (`et23`). Copies whose
  positions drift apart can each notice their own player natively and split.
  [Verification](../testing/enemies.md#enemy-sync-fourth-stage)


## Enemy sync, third stage

- **Design.** Copies stay native and damage stays native: a player is hurt only by the copy in their own game. Each
  copy goes after the nearest player instead of always the local Link: a remote Link within 30 m that is nearer by
  2 m (hysteresis toward the current target) takes it. Every peer then sees the enemy go after the same player.
  `update_enemy_targets` in `runtime/multiplayer_presence.c` chooses each tracked enemy's target every update.
- **Target block (1.9.0).** The enemy class keeps its battle target in a block at actor `+0xc48`: a process link
  at `+8` (`+0xc50`: unit, ID at `+0xc58`, acquired byte at `+0xc5c`), the target's position (`+0x18`), a copy of
  its matrix (`+0x24`) and more positions after it. `0x70007a3608` (block, link, matrix or null, position or null)
  sets it. With a null position it takes one from the link. Callers pass `PlayerInfo +0x68` (`0x7000bd4dd0`, the
  player's link). The AI calls it only when the target is not what it expects, never during a steady fight, so
  writing the block once is undone within frames. `0x7000aa6b60(actor)` returns `actor +0xc50` for an actor of the
  enemy class and null otherwise (site `mp_enemy_target_link`, the guard before the tick calls the setter).
- **Hooks.** `mp_enemy_target` (entry of `0x70007a3608`): when the new link's unit is this game's Link and the
  enemy has a redirect, pass the proxy's process link (guest memory, one per peer, `acquired` 0), the proxy's matrix
  (`+0x398`) and a null position. The tick calls the native setter itself when its choice changes, and only while
  the current target is a player (this Link or a proxy), not a horse or bait.
- **Profile.** With only the link swapped, the enemy noticed and turned to the proxy but stayed in
  `BattleWait`/`Noise`/`Cry`. Its engagement range (`0x70008677c4`, from `0x7000867638`) and much of the battle AI
  (114 callers of `0x700120cf00`) classify the target by its actor profile string (`0x7001070fd4` returns the
  profile; `0x700120cdf0` compares `"Player"`, `0x700120d060` `"NPC"`). The proxy's profile is `MapConstActive`.
  `mp_profile_player` hooks `0x700120cdf0` to return true for the current proxies (`enemy_proxies`, set only while
  enemy sync runs). A test that renamed the proxy profile to `"Player"` first proved this (`tgt50`). A second
  Bokoblin as a stand-in target behaved like the proxy (`tgt48`), so the gate was the profile, not the proxy actor.
- **Dead ends.** The alert action `0x700088d4e4` (checks for state "警戒", writes `TargetPos`) reads a fixed player
  link at action `+0x90`, set once from the AI tree and never rewritten; it is not the chase. Nothing changes in the
  enemy actor's first 0x2000 bytes or two pointer levels between idle and battle except `+0xc50`. A breakpoint
  on the AI tree update (`0x7001536ebc`) stalls the game.
- **Notice (protocol 27).** `SWMP_ENEMY_REACTION_NOTICE` (no damage) is sent while a copy's valid target is the
  local Link, every 2 s. Receivers set an unaware copy (target unit 0 or ID -1) on that peer's proxy, retried every
  0.5 s for 3 s after each notice.
- **Lynel.** Its target link at `+0xc50` stayed 0 while it turned and howled. The fourth stage found it uses the same
  block once it notices a player.
  [Verification](../testing/enemies.md#enemy-sync-third-stage)


## Enemy sync, second stage

- **Stasis (1.9.0).** The rune's apply function (`0x7000b3d68c`) skips an enemy whose actor flags (`+0x518`)
  have bit 6 set, which is the stopped bit. Otherwise it sends the enemy's receiver (the pointer at `+0x5f0`)
  message `0x03000003` with argument 0 through the rune's messenger. Release is `0x03000004` with argument 1.
  While stopped, `+0x51c` also has bit 6, `+0x710` gains bit 3 and `+0x520` loses bit 26. The send function is
  the new site `mp_actor_message` (`0x700140409c`: messenger, receiver, &type, argument, flag). Its sibling right
  after it calls vtable slot `+0x38` instead of `+0x30`. Peers send from the Cryonis manager's messenger
  (`mp_icemaker_manager` `+0x90`, the one `mp_icemaker_break` uses). The enemy runs the countdown itself
  (the rune's `0x0300000a`/`0x0300000b` pulses are only effects), so a copy stopped this way comes out with the
  caster's.
- **Stasis sync.** Hits gained two reactions, `SWMP_ENEMY_REACTION_STASIS` and `_RELEASE`, with zero damage,
  routed like hits. A copy stopped by this player's own Stasis (`stasis_here`) ignores peers' messages. A copy
  stopped for a peer (`stasis_remote`) is not reported back, and for 1 s after a peer's message no local change
  is reported. Events are ignored.
- **Bomb damage.** Receivers record each peer's blast point (`remote_blasts`). Damage an enemy takes within
  10 m and 1.5 s of one is not reported. The host keeps it as `blast_damage` and subtracts it from the owner's
  report. The owner holds a report made within 1.5 s of its own detonation for 0.6 s. Without the hold, the
  report reached the host before the bomb's pose did, and the host's copy then died from the blast on top.
- **Bosses.** Only `SiteBoss` and `Ganon` names are excluded. A Stone Talus (`Enemy_Golem_Junior`) keeps its
  health (300) at `+0x848` like the others, and writing 0 plays its native death and ore drops.
- **Blood Moon (1.9.0 TimeMgr).** In TimeMgr init (`0x7001425664`): the `WM_BloodyDay` handle is at `+0x11c`,
  the `WM_BloodyMoonTimer` handle at `+0x120` (loaded into `+0xc8`), the `WM_bloodyEndReserveTimer` handle at
  `+0x124` (loaded into `+0x144`), and `BloodyMoonProhibition` at `+0x140`. The calc adds the game time to
  `+0xc8`. The new-day function (`0x7001425e98`) compares the timer with 2520, plays `Demo011_0`
  (`0x7001425c5c`), runs the `BloodyMoon` schedule reset and zeroes the timer, or holds it at 2880 where the Blood
  Moon is prohibited. Before `FirstTouchdown` there is none. Like `WM_Time`, the game-data value is what the next
  update reads, so a write goes to both flag buffers (`f32_flags` in `runtime/services/test_warp.c`). The
  host's count comes from the event name (`framepace_event_name`). A client starts its own Blood Moon with
  `blood_moon_request` (`runtime/blood_moon.c`).
- **Protocol 26.** The enemy table header gained the host's timer (thousandths, `SWMP_BLOOD_MOON_UNKNOWN` when it
  cannot be read) and its Blood Moon count (10 bytes).
  [Verification](../testing/enemies.md#enemy-sync-second-stage)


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


## Enemy ranks

- **Native.** `ksys::LevelSensor` sits at `*(0x7001e3b998) + 0x1d0` in 1.9.0.
  - `0x7001186bdc` computes its points from `Ecosystem/LevelSensor.byml`: each `flag` entry is a
    `Defeated_*_Num` count times its `point`, and each count is capped (a value of 2000 counted as 10).
  - It stores the overall points at `+0x8`, the weapon points at `+0xc` (times `Level2WeaponPower` 0.012) and the
    enemy points at `+0x10` (times `Level2EnemyPower` 0.014).
  - The rank-up code (`not_rank_up`, around `0x7001186504`) compares the enemy points with each series' `value`.
    The Bokoblin series is Junior 4, Middle 16, Senior 32, Dark 48.
  - Its only caller is at `0x7001540b18`, and it runs as areas load.
  - The Great Plateau's placements don't rank up.
- **Sync.** `update_level` (`runtime/multiplayer_presence.c`):
  - The host reads the three floats and publishes them (`swmp_m1_publish_level`). `runtime/multiplayer.c` puts them
    in `SwmpLobby.level` while "Sync enemies" is on, and `mods/multiplayer/lobby.c` sends them as `STATE_LEVEL`.
    Each value must be within 0 to `SWMP_LEVEL_POINTS_MAX`.
  - A client with the option on keeps its own values (`level_follow.own`) and writes the host's every update. It
    also hands them to `rt_mp_level_points` through atomics; the `mp_level_points` patch calls that after the
    native calculation.
  - When following stops, the client's own values go back.
  [Verification](../testing/enemies.md#enemy-ranks)
