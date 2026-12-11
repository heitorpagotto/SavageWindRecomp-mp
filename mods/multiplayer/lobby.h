// Host-authoritative control plane. Poll with a caller-provided monotonic clock in milliseconds.
#pragma once

#include "session.h"
#include "transport.h"

#define SWMP_LOBBY_TIMEOUT_MS UINT64_C(5000)
#define SWMP_LOBBY_LINKS (2u * SWMP_MAX_PEERS)
#define SWMP_POSITION_INTERVAL_MS UINT64_C(50)
#define SWMP_POSITION_TIMEOUT_MS UINT64_C(1000)
#define SWMP_ENEMY_INTERVAL_MS UINT64_C(100)

typedef struct {
    SwmpPlayerSnapshot snapshot;
    uint64_t received_at;
} SwmpPosition;

typedef struct {
    SwmpEnvironment state;
    uint32_t area_id;  // zero when unavailable
    uint64_t received_at;
} SwmpHostEnvironment;

typedef struct {
    SwmpEnemyTable table;
    uint64_t received_at;  // zero until one arrives
} SwmpHostEnemies;

typedef struct {
    SwmpHorseTable table;
    uint64_t received_at;  // zero until one arrives
} SwmpPeerHorses;

typedef struct {
    SwmpEnemyPoseTable table;
    uint64_t received_at;  // zero until one arrives
} SwmpPeerEnemyPoses;

typedef struct {
    SwmpConnection connection;
    uint64_t connected_at;
    uint8_t binding[SWMP_BINDING_SIZE];
    uint8_t peer;  // unassigned until HELLO/WELCOME completes
    bool closing;
} SwmpLobbyLink;

typedef struct {
    SwmpTransport transport;
    SwmpSession session;
    SwmpCompatibility compatibility;
    SwmpLobbyLink links[SWMP_LOBBY_LINKS];
    uint64_t join_started_at;
    uint64_t next_position_at;
    uint32_t roster_epoch;  // host version of the reliable membership list
    SwmpPosition positions[SWMP_MAX_PEERS];
    SwmpEquipment equipment[SWMP_MAX_PEERS];
    SwmpHostEnvironment environment;
    SwmpHostEnemies enemies;  // client: the host's latest enemy table
    SwmpHostEnemies client_enemies[SWMP_MAX_PEERS];  // host: each client's latest table of the enemies it owns
    uint64_t next_enemies_at;
    SwmpPeerHorses horses[SWMP_MAX_PEERS];  // each remote peer's latest table of the horses its game runs
    uint64_t next_horses_at;
    SwmpPeerEnemyPoses enemy_poses[SWMP_MAX_PEERS];  // each remote peer's latest poses of the enemies its copies lead
    uint64_t next_enemy_poses_at;
    void (*peer_changed)(const char *name, bool joined, uint64_t now_ms);
    void (*pickup_received)(const SwmpPickup *pickup);
    // Host: a client's hit request. Client: a hit the host applied.
    void (*enemy_hit_received)(const SwmpEnemyHit *hit);
    // A PvP hit from another peer: on the host, a client's; on a client, one the host passed on.
    void (*player_hit_received)(const SwmpPlayerHit *hit);
    // Damage to a horse this game runs.
    void (*horse_hit_received)(const SwmpHorseHit *hit);
    uint32_t features;  // client: negotiated features; host: supported features
    bool pvp;           // host: its PvP option (set by the caller); client: the option in the host's latest batch
    // Host: its level sensor's points (set by the caller); client: the ones in the host's latest batch.
    bool level_valid;
    float level[3];
    bool joining;       // session ID is unknown until WELCOME
    bool waiting_welcome;
    char name[SWMP_PLAYER_NAME_SIZE];
    char invite[SWMP_INVITE_CODE_SIZE];
    SwmpRejectCode rejection;
    char error[SWMP_TRANSPORT_ERROR_SIZE];
} SwmpLobby;

void swmp_lobby_init(SwmpLobby *lobby, SwmpTransport transport);
bool swmp_lobby_host(SwmpLobby *lobby, const SwmpCompatibility *compatibility, const char *name,
                    const char *url, uint64_t session_id);
bool swmp_lobby_join(SwmpLobby *lobby, const SwmpCompatibility *compatibility, const char *name,
                    const char *url, const char *invite, uint64_t now_ms);
void swmp_lobby_set_equipment(SwmpLobby *lobby, SwmpGearSet gear);
// A sample with area_id zero withdraws local presence. Only the host can supply an environment.
void swmp_lobby_send_state(SwmpLobby *lobby, const SwmpPlayerSnapshot *local,
                           const SwmpEnvironment *environment, uint64_t now_ms);
void swmp_lobby_send_position(SwmpLobby *lobby, const SwmpPlayerSnapshot *local, uint64_t now_ms);
bool swmp_position_fresh(const SwmpPosition *position, uint64_t now_ms);
bool swmp_lobby_send_pickup(SwmpLobby *lobby, const SwmpPickup *pickup, uint64_t now_ms);
// The enemies this peer owns, at most every SWMP_ENEMY_INTERVAL_MS. A client sends them to the host. The host sends
// every client its own, nearest first, with the ones its clients sent within SWMP_POSITION_TIMEOUT_MS.
void swmp_lobby_send_enemies(SwmpLobby *lobby, const SwmpEnemyTable *table, uint64_t now_ms);
// A client sends the hit to the host. The host tells every client but the attacker, and the enemy's owner applies it.
bool swmp_lobby_send_enemy_hit(SwmpLobby *lobby, const SwmpEnemyHit *hit);
// PvP, while the host allows it: the hit this game found on another player.
bool swmp_lobby_send_player_hit(SwmpLobby *lobby, const SwmpPlayerHit *hit);
// The horses this game runs, at most every SWMP_POSITION_INTERVAL_MS. The host's message also has each client's table.
void swmp_lobby_send_horses(SwmpLobby *lobby, const SwmpHorseTable *table, uint64_t now_ms);
bool swmp_lobby_send_horse_hit(SwmpLobby *lobby, const SwmpHorseHit *hit);
// The poses of the enemies this game's copies lead, routed like horse tables.
void swmp_lobby_send_enemy_poses(SwmpLobby *lobby, const SwmpEnemyPoseTable *table, uint64_t now_ms);
// Consumes control, position and lifecycle events.
void swmp_lobby_poll(SwmpLobby *lobby, uint64_t now_ms);
bool swmp_lobby_start(SwmpLobby *lobby);
void swmp_lobby_leave(SwmpLobby *lobby);
