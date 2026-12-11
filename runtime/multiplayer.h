// The window thread owns transport and publishes copies to the menus and guest update.
#pragma once

#ifdef SW_MULTIPLAYER

#include "gamelib.h"
#ifdef __cplusplus
extern "C" {
#endif
#include "nvn/output_scale.h"
#include "lobby.h"
#include "direct.h"

typedef enum {
    SWMP_M1_HOST = 1,
    SWMP_M1_JOIN,
    SWMP_M1_LEAVE,
    SWMP_M1_START,
    SWMP_M1_NEW_INVITE,
    SWMP_M1_COPY,
    SWMP_M1_PASTE_REPLY,
} SwmpM1Action;

typedef struct {
    bool enabled, supported, pending, joining, awaiting_peer, failed, clipboard_error;
    SwmpDirectState direct;
    SwmpSession session;
    SwmpRejectCode rejection;
    // Present only while the peer's snapshot is fresh.
    uint16_t health_q4[SWMP_MAX_PEERS];
    uint8_t health_known;
} SwmpM1View;

typedef struct {
    uint64_t lobby_generation;  // zero when there is no admitted session
    SwmpRemoteRoster remotes;
    SwmpPosition positions[SWMP_MAX_PEERS];
    SwmpEquipment equipment[SWMP_MAX_PEERS];
    SwmpHostEnvironment environment;
    SwmpHostEnemies enemies;  // client: the host's latest enemy table
    SwmpHostEnemies client_enemies[SWMP_MAX_PEERS];  // host: each client's table of the enemies it owns
    SwmpPeerHorses horses[SWMP_MAX_PEERS];  // the horses each remote peer's game runs
    SwmpPeerEnemyPoses enemy_poses[SWMP_MAX_PEERS];  // the enemies each remote peer's copies lead
    uint8_t local_peer;
    bool host;
    bool pvp;  // the host's PvP option: players can hurt each other
    // Client: the host's level sensor points (overall, weapon, enemy), which rank enemies up as they load.
    bool level_valid;
    float level[3];
} SwmpM1Roster;

typedef enum {
    SWMP_NOTICE_JOINED,
    SWMP_NOTICE_LEFT,
    SWMP_NOTICE_LOCAL_LEFT,
} SwmpNoticeType;

typedef struct {
    SwmpNoticeType type;
    char name[SWMP_PLAYER_NAME_SIZE];
} SwmpNotice;

typedef struct {
    uint64_t generation;
    float above_head[3];
} SwmpNameAnchor;

typedef struct SwmpIndicatorOverlay {
    char names[SWMP_MAX_PEERS][SWMP_PLAYER_NAME_SIZE];
    float points[SWMP_MAX_PEERS][2], clip[4];
    float minimap_points[SWMP_MAX_PEERS][2];
    uint8_t visible, minimap_visible;
    bool map;
} SwmpIndicatorOverlay;

void swmp_m1_boot(const GameLibTables *game);
void swmp_m1_update(void);
void swmp_m1_shutdown(void);
void swmp_m1_set_enabled(bool enabled);
SwmpM1View swmp_m1_view(void);
// Game-thread reader. No guest references or transport state cross this boundary.
SwmpM1Roster swmp_m1_roster(void);
void swmp_m1_publish_state(uint64_t generation, const SwmpPlayerSnapshot *position,
                           SwmpGearSet gear, const SwmpEnvironment *environment, uint64_t now_ms);
void swmp_m1_publish_name_anchors(uint64_t generation, const SwmpNameAnchor anchors[SWMP_MAX_PEERS]);
#define SWMP_PICKUP_QUEUE 32u
bool swmp_m1_send_pickup(uint64_t generation, const SwmpPickup *pickup);
unsigned swmp_m1_take_pickups(uint64_t generation, SwmpPickup pickups[SWMP_PICKUP_QUEUE]);
// The table of the enemies this peer owns (NULL stops it). Any peer: hits to send, and hits received.
#define SWMP_ENEMY_HIT_QUEUE 32u
void swmp_m1_publish_enemies(uint64_t generation, const SwmpEnemyTable *table);
// Host: its level sensor's points, or NULL; sent with its position batches while enemies are synced.
void swmp_m1_publish_level(uint64_t generation, const float *level);
bool swmp_m1_send_enemy_hit(uint64_t generation, const SwmpEnemyHit *hit);
unsigned swmp_m1_take_enemy_hits(uint64_t generation, SwmpEnemyHit hits[SWMP_ENEMY_HIT_QUEUE]);
// PvP, while the host allows it: hits this game found on other players, and hits from other peers.
#define SWMP_PLAYER_HIT_QUEUE 16u
bool swmp_m1_send_player_hit(uint64_t generation, const SwmpPlayerHit *hit);
unsigned swmp_m1_take_player_hits(uint64_t generation, SwmpPlayerHit hits[SWMP_PLAYER_HIT_QUEUE]);
// The horses this game runs (NULL stops them), and damage to horses another game runs.
#define SWMP_HORSE_HIT_QUEUE 16u
void swmp_m1_publish_horses(uint64_t generation, const SwmpHorseTable *table);
bool swmp_m1_send_horse_hit(uint64_t generation, const SwmpHorseHit *hit);
unsigned swmp_m1_take_horse_hits(uint64_t generation, SwmpHorseHit hits[SWMP_HORSE_HIT_QUEUE]);
// The poses of the enemies this game's copies lead (NULL stops them).
void swmp_m1_publish_enemy_poses(uint64_t generation, const SwmpEnemyPoseTable *table);
SwmpIndicatorOverlay swmp_m1_indicator_overlay(const OutScale *output, const float world_to_clip[16]);
bool swmp_m1_weather(SwmpEnvironment *state);
// A null output checks whether the overlay needs to render.
size_t swmp_m1_notices(SwmpNotice notices[SWMP_MAX_PEERS]);
bool swmp_m1_can(const SwmpM1View *view, SwmpM1Action action);
// Settings (savagewind.ini: multiplayer, multiplayer_sync_environment, multiplayer_sync_enemies, multiplayer_pvp,
// multiplayer_show_names)
bool settings_multiplayer_enabled(void);
void settings_multiplayer_set(bool enabled);
bool settings_multiplayer_sync_environment(void);
void settings_multiplayer_set_sync_environment(bool enabled);
bool settings_multiplayer_sync_enemies(void);
void settings_multiplayer_set_sync_enemies(bool enabled);
bool settings_multiplayer_pvp(void);  // off by default; the host's decides
void settings_multiplayer_set_pvp(bool enabled);
bool settings_multiplayer_show_names(void);
void settings_multiplayer_set_show_names(bool enabled);
char *settings_multiplayer_name(void);  // (the lobby name: SWMP_PLAYER_NAME_SIZE bytes, window thread)
// The F1 page, the overlay and its name font (runtime/ui/multiplayer.mm), for runtime/ext.h
struct RtOverlayFrame;
struct ImFontAtlas;
void multiplayer_page_draw(bool in_game);
void multiplayer_overlay_draw(const struct RtOverlayFrame *frame);
void multiplayer_fonts_add(struct ImFontAtlas *atlas);
void swmp_m1_submit(SwmpM1Action action, const char *name);

#ifdef __cplusplus
}
#endif
#endif
