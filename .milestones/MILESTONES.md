# Milestone ledger

Last reviewed 2026-11-26. Status values include `complete`, `in progress`, `partial`, `not started`, and `blocked`.
Completion requires demonstrated acceptance criteria. Synthetic, build, network, and gameplay evidence have distinct scopes.

## M0 — Protocol and session foundation

Status: **complete for synthetic scope**.

Goal: establish a testable, game-independent core before touching guest state or networking libraries.

Delivered:

- Explicit version-1 packet header and validation.
- Fixed-size player snapshot codec with endian-safe serialization.
- Eight-peer host/client session model and per-channel sequence filtering.
- Abstract transport interface with no backend dependency.
- In-process eight-Link demo and focused C tests.
- Makefile targets for the tests and demo.

Accepted by:

- `make CC=gcc test-multiplayer` prints `multiplayer core: ok`.
- `make CC=gcc multiplayer-demo` reports 8 Links, 560 deliveries, and one rejected duplicate.
- GCC static analysis finds no diagnostics in the protocol/session/demo sources.

Limit: nothing is linked into Savage Wind and no network connection is made.

## M1 — Native multiplayer build and internet lobby

Status **accepted by the project owner**. The owner confirmed Windows and Linux could join when the friend
hosted and approved starting M2. Hosting from the owner's network still needs diagnosis. See the
[test record](TESTING.md) for the verification scope and open cases.
The [direct multiplayer handoff](DIRECT_MULTIPLAYER_HANDOFF.md#security-findings) records the open transport security findings.

Delivered

- Eight-peer host-authoritative lobby, compatibility handshake, roster changes, START, ping/pong, and deterministic
  coverage for capacity, build and feature mismatch, spoofing, cancellation, disconnect, and late join.
- WebRTC with reliable ordered control/event channels and an unreliable unordered state channel. The two-message
  clipboard exchange carries per-peer invites and replies. [Player flow](../mods/multiplayer/README.md#build-and-play)
- Localized F1 overlay lobby UI, reset and exit cleanup, and a copied admitted roster with slot generations.
- Default-off persisted enable setting and a native Options page with the same lobby controls.
- Strict 1.9.0 Great Plateau placeholder lifecycle. The Windows prototype visibly rendered two rocks in each of
  three live instances. The native build requests an NPC for each peer. [Test record](TESTING.md#m1-windows-presence-check)

Acceptance criteria

- Build the native multiplayer Savage Wind app on Windows and Linux/Vulkan. The Multiplayer tab is visible in
  F1 Settings and a Multiplayer page is reachable from the game's System > Options.
- Both surfaces share one enable/disable setting and session state. Enable exposes Host and Join. Disable during
  a session leaves or closes it and cleans up the lobby and placeholders. Single-player play and user data
  remain available.
- Fresh Windows and Linux/Vulkan installs can start multiplayer and exchange an invite and reply through chat
  without deploying a signaling server. Invalid, mismatched, or expired replies leave existing peers connected.
- A host can invite seven clients to the same lobby. Incompatible builds are rejected with a localized error.
- Verify authenticated, encrypted lobby traffic on Windows and Linux, with each OS hosting a peer on the other.
  Verify a direct ICE path across two external networks.
- In the supported 1.9.0 test area, each peer sees one visible NPC placeholder per admitted remote peer,
  including peers who joined earlier. Rejected joins spawn nothing. Leave, disconnect, disable,
  and reboot clear the appropriate placeholders and release session resources and guest references.
- Movement and basic animation synchronization begin in M2.

## M2 — Remote Link presence

Status **complete**. The owner accepted M2 and moved the remaining manual validation to
[M7](#m7--deferred-manual-validation). The main field supports nearby remote Link proxies driven by peer position,
facing and native idle, walk, run, sprint and jump clips. The F1 multiplayer roster displays reported
quarter-heart health. Windows Slate travel preserved the lobby and nearby presence recovered after reunion.
Two Windows instances rendered proxies in the same shrine and withheld them across different shrines.
Two native shrine round trips retired and restored both proxies while the original lobby stayed connected.
The Windows range test verified 50 m spawn and 60 m retention. A single renderer kept seven fixture-driven
proxies active through measured 30, 60, 90, and 120 FPS. Four full Windows games held mutual presence
for 90 seconds.

Goal: every peer sees the other seven players as Links using existing game assets.

Planned deliverables:

- Version-aware game sites/patches for player observation and remote proxy lifecycle.
- Stable network identity for remote actors; no guest pointer crosses the network or survives a reboot.
- Snapshot interpolation/extrapolation, teleport/area transition handling, animation mapping, and visibility rules.
- Join-in-progress resync and peer removal cleanup.
- An independently maintained multiplayer release number, starting at `0.1.0`. Append `-<multiplayer version>-mp`
  to the full Savage Wind version, for example `0.6.0-alpha.6-0.1.0-mp`.

Acceptance criteria:

- Movement, facing, common actions, and health converge correctly.
- Loss and jitter do not let remote proxies corrupt guest state or become the local-player singleton.
- Plateau/interior/travel transitions and late join are tested at 30/60/90/120 FPS where relevant.
- Windows and Linux Make targets report the same combined release label. The lobby checks protocol and build
  compatibility independently of the release label.

## M2.5 — Time, weather, and full Link synchronization

Status **complete**. Host time and weather sync, remote Link animation and equipment playback,
and player markers on the full map and minimap are implemented.
[Current handoff](HANDOFF.md)
The first slice also added admission notifications.
Protocol 8 extends the passive weapon, shield and bow slots to the installed numbered
equipment catalog. [Equipment checkpoint](handoff/equipment.md#m25-installed-weapon-catalog)
Protocol 10 adds material carry animations and visual replication for held,
dropped, and thrown items. [Item checkpoint](handoff/equipment.md#m25-held-materials-and-item-releases)
  Protocol 11 adds fast-travel dissolve state. The traversal update also adds
  ladder clips and the narrow tree-top hold.
  [Traversal checkpoint](handoff/traversal.md#m25-fast-travel-and-narrow-climbs)
New native clips cover
landing, standing draw, attacks, charge and stow for three melee families,
grounded throw wind-up, aim and release with one- and two-handed boomerang catches, shield guard blends and reactions,
crouch, and grounded bow draw, reload, aim, release and stow with native bowstring playback
and passive nocked visuals for all six inventory arrow types,
raised-shield movement and shield surfing,
slow and fast swimming with turns, directional targeting strokes, directional wall climbing and jumps,
wall approach, mantle and release, grounded lock-on dodges and backflips with landing clips, hit,
knockdown and fall-damage recovery clips, and gliding with a passive canopy that banks with
Link during turns. Grounded locomotion and equipment share buffered playback, and standing jumps
start at the sampled animation phase. Default hair and equipped armor use skinned models that follow
the remote proxy. Protocol 7 adds native dye indices and body masking. Representative
dye and masking cases passed in two Windows games at 30 FPS. [Appearance evidence](testing/appearance.md#m25-armor-colors-and-base-skin-clipping)
Additional equipment and animation coverage remains in the backlog. See the
[playback handoff](handoff/playback.md#m25-remote-movement-and-standing-jump-playback) and
[animation backlog](NEXT.md#remaining-animation-work).

Goal: clients share the host's time of day and weather, and every player sees the other Links' equipped
gear, animations, and locations on the in-game map.

Planned deliverables:

- Host-authoritative time of day and weather, including clock progression and weather transitions. Expose
  one multiplayer setting to enable or disable both, enabled by default.
- Show `[UserName] connected to the game` to the host and existing peers when the host admits a player.
- Show a named disconnect notice to other players and a local notice when the player's own session ends.
- Display player names above their remote Links. Add a multiplayer setting to hide the names,
  with name display enabled by default.
- Show remote players' reported locations as markers on the in-game map screen.
- Reliable appearance and equipment updates keyed by `equipment_revision`, covering every armor slot,
  weapons, shields, and bows, including equip, unequip, drawn, and stowed states.
- Full remote animation playback, covering traversal, locomotion, equipment use, and combat animations.
- Initial state and resync for late join, reconnect, and travel.

Acceptance criteria:

- With the default setting enabled, Windows and Linux clients converge on the host's time of day and observe
  consistent weather transitions when sharing an area, including after joining late, reconnecting, or
  traveling. Disabling the setting leaves time and weather under local game control.
- The join notification uses the admitted player's in-game name and appears once per successful admission.
- Verify that overhead names follow remote Links and can be hidden with the setting.
- Map markers follow remote players on the displayed map. Verify that markers appear after joining,
  update after travel, and disappear when a player leaves or moves outside the displayed map.
- Each peer sees other Links' armor, weapons, shields, and bows update as players change equipment. Their
  remote animations match the actions they perform, including combat animations.
- Changes in a peer's gear or animation leave the receiving player's inventory and controls independent.

## M3 — Combat, enemies, and PvP

Status **in progress**. Native lock-on and owner-driven ragdoll playback are verified on Windows.
Native hit confirmation and reactions to peer attacks are the next checkpoint.
[Checkpoint](HANDOFF.md#m3-remote-player-actors)
Enemy sync, first stage (Linux): host-authoritative enemy health and deaths, replayed hit reactions,
and the host's drops as shared items. Enemies do not yet react to other players or sync positions.
[Checkpoint](HANDOFF.md#enemy-sync-first-stage-committed-29db394-linux)
Enemy sync, second stage (Linux): Stasis on every peer's copy, other players' bomb damage counted once,
overworld bosses, and the host's Blood Moon on every peer.
[Checkpoint](HANDOFF.md#enemy-sync-second-stage-stasis-bombs-bosses-blood-moon-committed-9602202-linux)
Enemy sync, third stage (Linux): every peer's copy goes after the nearest player, local or remote, and a copy
that notices its player alerts the other peers' copies. Damage stays native to each player's own game.
[Checkpoint](HANDOFF.md#enemy-sync-third-stage-enemies-fight-every-player-committed-afa10c9-linux)
Enemy sync, fourth stage (Linux): a copy that never saw its own player joins the fight when a peer's copy notices
that peer, and copies only switch to a remote player whose own copy is fighting them.
[Checkpoint](HANDOFF.md#enemy-sync-fourth-stage-unaware-copies-join-the-fight-uncommitted-linux)
Enemy sync, fifth stage (Linux): copies that fight a remote player follow the copy that fights that player in its own
game, so copies stay together. Tested with placed archers, a Lynel, and a Molduga that isn't covered yet.
[Checkpoint](HANDOFF.md#enemy-sync-fifth-stage-copies-converge-on-the-fighting-copy-uncommitted-linux)
Enemy sync, sixth stage (Linux): followers replay the leader's attacks, Molduga follows the lowest peer whose copy
hunts, and notices slow down while an enemy stands. Three peers and 60 FPS were checked.
[Checkpoint](HANDOFF.md#enemy-sync-sixth-stage-molduga-replayed-attacks-quieter-notices-uncommitted-linux)
PvP and arrow sync, first stage (Linux): a host option lets players hurt each other with swings, arrows and magic
rods, with native damage, death and elements on the target. Fired arrows fly and land for every peer.
[Checkpoint](HANDOFF.md#pvp-and-arrow-sync-first-stage-committed-c5cae26-linux)
PvP, second stage (Linux): bursts splash nearby players, the elemental blades carry their element, armor defense
reduces PvP damage, the attacker gets a spark and a swing hit stop, and rod bullets must leave Link's rod.
[Checkpoint](HANDOFF.md#pvp-second-stage-splash-elemental-blades-armor-hit-feedback-rod-ownership-committed-d5304ec-linux)
PvP follow-up (Linux): head-height arrow hits count as direct again, the remote Link shows ice glints when frozen,
and the Thunderblade and the Ice and Shock Arrow splashes were checked.
[Checkpoint](HANDOFF.md#pvp-follow-up-head-height-arrow-hits-frozen-glints-more-checks-committed-5ecc7fe-linux)
PvP follow-up 2 (Linux): a placed Wizzrobe's bullets are rejected, the hit stop no longer breaks Death Mountain's
plume, the spark is the flint's, and three peers and 60 FPS were checked.
[Checkpoint](HANDOFF.md#pvp-follow-up-2-wizzrobe-check-the-dark-star-three-peers-60-fps-committed-58e943f-linux)
Enemy ranks, arrow pickups, glide bank (Linux): clients load enemies at the host's ranks (a silver Bokoblin is silver
for everyone), landed Normal Arrows can be picked up by any player and no longer hurt, and the remote glider keeps
its bank through a turn.
[Checkpoint](HANDOFF.md#enemy-ranks-arrow-pickups-glide-bank-uncommitted-linux)

Goal: peers fight the same enemies with synchronized movement, health, and behavior. Enemies can respond
to any player in the encounter, and peers can damage one another without duplicate authoritative damage.

Planned deliverables:

- Stable actor identity mapping for networked enemies.
- Host-authoritative enemy spawn, despawn, position, facing, and movement for peers in the same area and phase.
- Synchronize enemy awareness, target selection and switching, attacks, and reactions to each player's actions,
  including hit reactions, stagger, knockback, and status effects.
- Client damage requests with host validation and idempotent authoritative results.
- Shared enemy health and death, with authoritative state resync after late join, reconnect, or area re-entry.
- PvP rules that preserve the base combat feel and avoid feedback loops.
- Ownership/rate/range checks and reconciliation after prediction disagreement.

Acceptance criteria:

- Players in the same encounter see the enemy at a convergent position and facing throughout movement and combat.
- In a shared encounter, have different players draw aggro, cause hit reactions, and become the target of attacks.
  Verify that each peer sees the same target changes, attacks, and reactions, and that enemy attacks resolve
  against the intended players.
- Multiple peers damaging one enemy observe one convergent health and death outcome.
- After late join, reconnect, or area re-entry, players see the current enemy state without duplicate actors
  or defeated enemies reappearing due to resync.
- Replayed, duplicated, forged, stale, and out-of-range requests are rejected.
- PvP works in both directions with consistent health and death state.
- High latency, packet loss, and simultaneous-hit cases are reproducible in tests.

## M3.5 — Main boss encounters

Status: **not started**. Starts after M3's entity and enemy sync is polished.

Goal: players fight the Divine Beast Blights and Calamity Ganon together. Each participant's world runs its own
native boss and completion, while one player owns the boss's health. Decisions are in
[D016](DECISIONS.md#d016--main-boss-encounters).

Scope: the four Blights, Calamity Ganon, the Blights that appear in Hyrule Castle, and Dark Beast Ganon. Master
Kohga and the DLC bosses (Monk Maz Koshia, the Champions' Ballad fights) are still to be decided. Overworld bosses
(Hinox, Stalnox, Talus, Molduga, Lynel) stay in M3 enemy sync.

Divine Beast rules:

- Terminals are not synced. Each player activates their own. Only a player whose own world has all terminals can
  take part in that beast's fight. Shared terminal progress belongs to story sync (M4).
- When an eligible player activates the main control unit, every other eligible player inside that beast is
  teleported to the arena. The teleport is forced, but it waits until the player is in a safe state: grounded,
  not in a cutscene, menu, or loading, and not falling, swimming, or climbing. A timeout ends the wait.
- Players without all terminals stay where they are and do not fight. They must not see a remote Link fighting an
  empty arena.
- A player who completes the terminals while a fight is running joins that fight on activating the main control
  unit, at the owner's current health and phase. If the boss dies first, they get a normal solo fight later.

Hyrule Castle rules:

- When a player enters the Sanctum, nearby players are teleported in with them under the same safe-state rule.
- Players who enter mid-fight join it at the owner's health and phase, even if they freed fewer Divine Beasts.
  The owner's health overrides the joiner's starting health.
- A player who enters after the others defeated Ganon gets a normal fight. The game does not save Ganon as
  defeated, so the boss is always alive in that player's world.

Planned deliverables:

- Encounter ownership: the player who starts the fight owns the boss's health and death, and ownership moves to
  another participant if the owner leaves.
- Joining mid-fight: the joiner's copy takes the owner's health and crosses the native phase thresholds itself.
- An intro barrier that holds the boss until every participant's intro cutscene ends.
- Health scaling by the number of participants, as a host option.
- Boss-specific object sync: Waterblight's Cryonis blocks, the bomb in Fireblight's phase 2, and Windblight's drones.
- Death and rejoin in a running fight.
- Dark Beast Ganon on horseback, and a policy for the ending, which returns every participant to their pre-fight save.

Health scaling:

- Scale maximum health by the number of participants when the fight starts.
- When a participant dies or leaves, keep the health percentage and lower the maximum.
- Do not scale back up when a participant rejoins.

Death and rejoin:

- A participant who dies reloads their own save. If their save still has all terminals, activating the main control
  unit (or entering the Sanctum) while the fight is running joins it as a mid-fight joiner.
- If the remaining players defeat the boss first, the player who died gets a fresh fight in their own world and
  owns it.
- To check in game: which autosaves a Divine Beast makes at terminals and at the start of the fight.

Acceptance criteria:

- Two and three eligible players are teleported into each Blight fight and see one health and phase.
- An ineligible player in the same beast is neither teleported nor shown the fight.
- Joining mid-fight, dying and rejoining, the owner leaving, and the lone-winner case have documented outcomes.
- Every participant gets their own native completion and reward, and non-participants do not.
- Calamity Ganon works with players who freed different numbers of Divine Beasts.
- Game version, FPS, GPU/driver, settings, and peer count are recorded.

## M4 — Shared world, story, and chests

Status: **not started**.

Goal: players share main-story progression and receive individual rewards from shared chest interactions.

Planned deliverables:

- An allowlisted schema for multiplayer-safe story flags and world phases.
- Host-authoritative, ordered, idempotent flag transactions and resync snapshots.
- Chest-open transaction with one eligibility record and one reward per player.
- Explicit policy for inventory-full, absent, disconnected, and late-joining players.
- Durable transaction journal plus save backup/recovery behavior.

Acceptance criteria:

- A defined main-quest slice completes together and resumes consistently after reconnect/restart.
- No blanket flag-table copy occurs; private/transient flags remain local.
- Opening a chest cannot duplicate or lose grants after retransmission or reconnect.
- Eight-player simultaneous interactions converge to one world state.

## M5 — Full main-campaign playthrough

Status: **not started**.

Goal: complete the supported main campaign from a clean save with up to eight players.

Planned deliverables:

- Area, dungeon, shrine, cutscene, warp, death/revival, and quest compatibility work. Main boss encounters
  are in M3.5.
- Recovery/resync tools for disconnects and divergent clients.
- A documented support matrix and known limitations.

Acceptance criteria:

- A recorded clean-save campaign run reaches the ending with shared story state.
- Rejoin, host restart, death, travel, cutscenes, and boss transitions have documented outcomes.
- Game version, FPS, GPU/driver, settings, and network conditions are recorded.
- No Nintendo data, generated game code, saves, or extracted content enters the repository or release archive.

## M6 — Release hardening

Status **not started**.

Goal: ship maintainable native multiplayer builds for every supported Savage Wind platform, currently Windows
and Linux/Vulkan.

Planned deliverables:

- Stable protocol and build compatibility policy, reproducible native builds, and a documented manual upstream
  release update procedure.
- Security review, fuzzing, malformed-packet tests, dependency audit, and resource limits.
- Localization, diagnostics, privacy notice, and troubleshooting documentation.

Acceptance criteria:

- Build and verify the native app on a fresh setup for each maintained platform. Exercise enable, Host, Join,
  Leave, disable, and single-player operation using the built-in Settings.
- Build outputs intended for distribution contain only redistributable files.
- Long-running eight-player soak tests pass with bounded memory and queues.
- On a subsequent Savage Wind release, apply the multiplayer changes and verify the two platform builds, both
  Settings surfaces, and compatible cross-platform lobbies.

## M7 — Deferred manual validation

Status **not started**. The owner can run these checks independently of M2.5 and later implementation.

- **Eight-game soak.** With matching builds in the same supported area, confirm that all eight full game
  instances hold seven remote Links each for a sustained session. Include a late join after START and
  check actor cleanup after one peer leaves. Record per-client logs, screenshots and measured FPS.
- **Linux AppImage.** Build and launch the package, verify its bundled dependencies, and confirm that the
  artifact name and running app report the same combined release label as the matching Windows build.
- **Mixed Windows/Linux gameplay.** Test both host directions with matching builds. Confirm nearby remote
  Links are visible in the same supported area and reappear after peers reunite following Slate travel.
  Record both logs and player locations if either peer fails to reappear within the supported range.

See the [test record](testing/m2.md#m2-acceptance-follow-up) for the four-game soak, Windows ZIP, and Linux
build and loopback results.

## Dependency order

The implementation order is M0 → M1 → M2 → M2.5 → M3 → M3.5 → M4 → M5 → M6. Story work follows stable actor
identity, resync, and transaction semantics. M7 tracks independent manual validation.
