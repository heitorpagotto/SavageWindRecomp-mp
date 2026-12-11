#ifdef SW_MULTIPLAYER
#include "multiplayer.h"
#include "multiplayer_assets.h"

#include "ext.h"
#include "framepace.h"
#include "game_place.h"
#include "game_sites.h"
#include "hle.h"
#include "random.h"
#include "settings.h"
#include "ui_layout.h"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_stdinc.h>
#include <rtc/rtc.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>

typedef struct {
    SwmpM1Action action;
    char name[SWMP_PLAYER_NAME_SIZE];
} Command;

// The window thread publishes copies to the render and game threads.
static pthread_mutex_t view_lock = PTHREAD_MUTEX_INITIALIZER;
static SwmpM1View view;
static SwmpM1Roster roster;
static SwmpPosition local_position;
static SwmpNameAnchor name_anchors[SWMP_MAX_PEERS];
static SwmpGearSet local_gear;
static SwmpEnvironment local_environment;
static bool environment_valid;
static float local_level[3];  // the host's level sensor points (swmp_m1_publish_level)
static bool level_valid;
static SwmpPickup incoming_pickups[SWMP_PICKUP_QUEUE], outgoing_pickups[SWMP_PICKUP_QUEUE];
static unsigned incoming_count, outgoing_count;
static SwmpEnemyTable local_enemies;
static bool enemies_valid;
static SwmpEnemyHit incoming_hits[SWMP_ENEMY_HIT_QUEUE], outgoing_hits[SWMP_ENEMY_HIT_QUEUE];
static unsigned incoming_hit_count, outgoing_hit_count;
static SwmpPlayerHit incoming_player_hits[SWMP_PLAYER_HIT_QUEUE], outgoing_player_hits[SWMP_PLAYER_HIT_QUEUE];
static unsigned incoming_player_hit_count, outgoing_player_hit_count;
static SwmpHorseTable local_horses;
static bool horses_valid;
static SwmpEnemyPoseTable local_enemy_poses;
static bool enemy_poses_valid;
static SwmpHorseHit incoming_horse_hits[SWMP_HORSE_HIT_QUEUE], outgoing_horse_hits[SWMP_HORSE_HIT_QUEUE];
static unsigned incoming_horse_hit_count, outgoing_horse_hit_count;
static struct {
    SwmpNotice notice;
    uint64_t expires_at;
} notices[SWMP_MAX_PEERS];
static size_t next_notice;
static const uint64_t notice_duration_ms = UINT64_C(5000);
static Command command;
static bool stop_requested;

// Window thread only.
static SwmpCompatibility compatibility;
static SwmpDirect *direct;
static SwmpWebrtc *rtc;
static SwmpLobby lobby;
static uint64_t lobby_generation;
static SwmpConnection reply_connection;
static bool clipboard_error;

static void pickup_received(const SwmpPickup *pickup) {
    pthread_mutex_lock(&view_lock);
    if (roster.lobby_generation == lobby_generation && incoming_count < SWMP_PICKUP_QUEUE)
        incoming_pickups[incoming_count++] = *pickup;
    pthread_mutex_unlock(&view_lock);
}

static void enemy_hit_received(const SwmpEnemyHit *hit) {
    pthread_mutex_lock(&view_lock);
    if (roster.lobby_generation == lobby_generation && incoming_hit_count < SWMP_ENEMY_HIT_QUEUE)
        incoming_hits[incoming_hit_count++] = *hit;
    pthread_mutex_unlock(&view_lock);
}

static void player_hit_received(const SwmpPlayerHit *hit) {
    pthread_mutex_lock(&view_lock);
    if (roster.lobby_generation == lobby_generation && incoming_player_hit_count < SWMP_PLAYER_HIT_QUEUE)
        incoming_player_hits[incoming_player_hit_count++] = *hit;
    pthread_mutex_unlock(&view_lock);
}

bool swmp_m1_send_player_hit(uint64_t generation, const SwmpPlayerHit *hit) {
    pthread_mutex_lock(&view_lock);
    bool queued = generation && roster.lobby_generation == generation && roster.pvp &&
        outgoing_player_hit_count < SWMP_PLAYER_HIT_QUEUE;
    if (queued) outgoing_player_hits[outgoing_player_hit_count++] = *hit;
    pthread_mutex_unlock(&view_lock);
    return queued;
}

unsigned swmp_m1_take_player_hits(uint64_t generation, SwmpPlayerHit hits[SWMP_PLAYER_HIT_QUEUE]) {
    pthread_mutex_lock(&view_lock);
    unsigned count = generation && roster.lobby_generation == generation ? incoming_player_hit_count : 0;
    memcpy(hits, incoming_player_hits, count * sizeof *hits);
    if (count) incoming_player_hit_count = 0;
    pthread_mutex_unlock(&view_lock);
    return count;
}

static void horse_hit_received(const SwmpHorseHit *hit) {
    pthread_mutex_lock(&view_lock);
    if (roster.lobby_generation == lobby_generation && incoming_horse_hit_count < SWMP_HORSE_HIT_QUEUE)
        incoming_horse_hits[incoming_horse_hit_count++] = *hit;
    pthread_mutex_unlock(&view_lock);
}

bool swmp_m1_send_horse_hit(uint64_t generation, const SwmpHorseHit *hit) {
    pthread_mutex_lock(&view_lock);
    bool queued = generation && roster.lobby_generation == generation && outgoing_horse_hit_count < SWMP_HORSE_HIT_QUEUE;
    if (queued) outgoing_horse_hits[outgoing_horse_hit_count++] = *hit;
    pthread_mutex_unlock(&view_lock);
    return queued;
}

unsigned swmp_m1_take_horse_hits(uint64_t generation, SwmpHorseHit hits[SWMP_HORSE_HIT_QUEUE]) {
    pthread_mutex_lock(&view_lock);
    unsigned count = generation && roster.lobby_generation == generation ? incoming_horse_hit_count : 0;
    memcpy(hits, incoming_horse_hits, count * sizeof *hits);
    if (count) incoming_horse_hit_count = 0;
    pthread_mutex_unlock(&view_lock);
    return count;
}

void swmp_m1_publish_enemy_poses(uint64_t generation, const SwmpEnemyPoseTable *table) {
    pthread_mutex_lock(&view_lock);
    if (generation && generation == roster.lobby_generation) {
        enemy_poses_valid = table != NULL;
        if (table) local_enemy_poses = *table;
    }
    pthread_mutex_unlock(&view_lock);
}

void swmp_m1_publish_horses(uint64_t generation, const SwmpHorseTable *table) {
    pthread_mutex_lock(&view_lock);
    if (generation && generation == roster.lobby_generation) {
        horses_valid = table != NULL;
        if (table) local_horses = *table;
    }
    pthread_mutex_unlock(&view_lock);
}

void swmp_m1_publish_level(uint64_t generation, const float *level) {
    pthread_mutex_lock(&view_lock);
    if (generation && generation == roster.lobby_generation) {
        level_valid = level != NULL;
        if (level) memcpy(local_level, level, sizeof local_level);
    }
    pthread_mutex_unlock(&view_lock);
}

void swmp_m1_publish_enemies(uint64_t generation, const SwmpEnemyTable *table) {
    pthread_mutex_lock(&view_lock);
    if (generation && generation == roster.lobby_generation) {
        enemies_valid = table != NULL;
        if (table) local_enemies = *table;
    }
    pthread_mutex_unlock(&view_lock);
}

bool swmp_m1_send_enemy_hit(uint64_t generation, const SwmpEnemyHit *hit) {
    pthread_mutex_lock(&view_lock);
    bool queued = generation && roster.lobby_generation == generation && outgoing_hit_count < SWMP_ENEMY_HIT_QUEUE;
    if (queued) outgoing_hits[outgoing_hit_count++] = *hit;
    pthread_mutex_unlock(&view_lock);
    return queued;
}

unsigned swmp_m1_take_enemy_hits(uint64_t generation, SwmpEnemyHit hits[SWMP_ENEMY_HIT_QUEUE]) {
    pthread_mutex_lock(&view_lock);
    unsigned count = generation && roster.lobby_generation == generation ? incoming_hit_count : 0;
    memcpy(hits, incoming_hits, count * sizeof *hits);
    if (count) incoming_hit_count = 0;
    pthread_mutex_unlock(&view_lock);
    return count;
}

bool swmp_m1_send_pickup(uint64_t generation, const SwmpPickup *pickup) {
    pthread_mutex_lock(&view_lock);
    bool queued = generation && roster.lobby_generation == generation && outgoing_count < SWMP_PICKUP_QUEUE;
    if (queued) outgoing_pickups[outgoing_count++] = *pickup;
    pthread_mutex_unlock(&view_lock);
    return queued;
}

unsigned swmp_m1_take_pickups(uint64_t generation, SwmpPickup pickups[SWMP_PICKUP_QUEUE]) {
    pthread_mutex_lock(&view_lock);
    unsigned count = generation && roster.lobby_generation == generation ? incoming_count : 0;
    memcpy(pickups, incoming_pickups, count * sizeof *pickups);
    if (count) incoming_count = 0;
    pthread_mutex_unlock(&view_lock);
    return count;
}

// Call with view_lock held.
static void add_notice(SwmpNoticeType type, const char *name, uint64_t now) {
    notices[next_notice].notice = (SwmpNotice){.type = type};
    if (name) strcpy(notices[next_notice].notice.name, name);
    notices[next_notice].expires_at = now + notice_duration_ms;
    next_notice = (next_notice + 1) % SWMP_MAX_PEERS;
}

static void peer_changed(const char *name, bool joined, uint64_t now) {
    pthread_mutex_lock(&view_lock);
    if (view.enabled && !stop_requested)
        add_notice(joined ? SWMP_NOTICE_JOINED : SWMP_NOTICE_LEFT, name, now);
    pthread_mutex_unlock(&view_lock);
}

size_t swmp_m1_notices(SwmpNotice out[SWMP_MAX_PEERS]) {
    uint64_t now = plat_now_ns() / UINT64_C(1000000);
    size_t count = 0;
    pthread_mutex_lock(&view_lock);
    for (size_t i = 0; i < SWMP_MAX_PEERS; i++) {
        size_t index = (next_notice + i) % SWMP_MAX_PEERS;
        if (notices[index].expires_at <= now) continue;
        if (out) out[count] = notices[index].notice;
        count++;
    }
    pthread_mutex_unlock(&view_lock);
    return count;
}

static bool read_build_id(uint8_t *out, size_t size, const char *hex) {
    static const char digits[] = "0123456789abcdef";
    if (!hex || strlen(hex) != 2 * size) return false;
    for (size_t i = 0; i < size; i++) {
        const char *hi = strchr(digits, hex[2 * i]), *lo = strchr(digits, hex[2 * i + 1]);
        if (!hi || !lo) return false;
        out[i] = (uint8_t)(((hi - digits) << 4) | (lo - digits));
    }
    return true;
}

void swmp_m1_boot(const GameLibTables *game) {
    compatibility = (SwmpCompatibility){
        .protocol = SWMP_PROTOCOL_VERSION, .mod_version = {0, 1, 0}, .game_version = {1, 9, 0},
    };
    // A gamelib ID also encodes local compiler/CPU flags. Use the common source identity for wire compatibility.
    bool supported = game && game->version && !strcmp(game->version, "1.9.0") && *game->nmodules &&
        g_site.mp_presence_tick && g_site.actor_index_assign && g_site.actor_index_resolve &&
        g_site.actor_index_release && g_site.actor_link_release;
    if (supported &&
        (!read_build_id(compatibility.game_build, sizeof compatibility.game_build, game->modules[0].build_id) ||
         !read_build_id(compatibility.savage_build, sizeof compatibility.savage_build, SWMP_RUNTIME_ID))) {
        LOG("[multiplayer] invalid source or game build identity\n");
        supported = false;
    }
    if (supported) LOG("[multiplayer] source ID: %s, game build: %s\n", SWMP_RUNTIME_ID, game->modules[0].build_id);
    pthread_mutex_lock(&view_lock);
    view = (SwmpM1View){
        .enabled = settings_multiplayer_enabled(), .supported = supported,
    };
    pthread_mutex_unlock(&view_lock);
}

static bool start_transport(void) {
    if (rtc) return true;
    direct = swmp_direct_create();
    if (!direct) return false;
    rtcPreload();
    static const char *ice_servers[1];
    const char *stun = getenv("SAVAGEWIND_MP_STUN");
    ice_servers[0] = stun ? stun : "stun:stun.l.google.com:19302";
    SwmpWebrtcConfig config = {
        .ice_servers = ice_servers, .ice_server_count = *ice_servers[0] ? 1 : 0,
        .connect_timeout_ms = SWMP_DIRECT_TIMEOUT_MS,
    };
    rtc = swmp_webrtc_create(config, swmp_direct_signaling(direct));
    if (!rtc) {
        rtcCleanup();
        swmp_direct_destroy(direct);
        direct = NULL;
        return false;
    }
    swmp_lobby_init(&lobby, swmp_webrtc_transport(rtc));
    lobby.peer_changed = peer_changed;
    lobby.pickup_received = pickup_received;
    lobby.enemy_hit_received = enemy_hit_received;
    lobby.player_hit_received = player_hit_received;
    lobby.horse_hit_received = horse_hit_received;
    return true;
}

static void stop_transport(void) {
    if (!rtc) return;
    swmp_webrtc_destroy(rtc);
    swmp_direct_destroy(direct);
    rtc = NULL;
    direct = NULL;
    reply_connection = 0;
    rtcCleanup();
}

void swmp_m1_shutdown(void) {
    stop_transport();
    memset(&lobby, 0, sizeof lobby);
    lobby_generation = 0;
    clipboard_error = false;
    pthread_mutex_lock(&view_lock);
    view = (SwmpM1View){0};
    roster = (SwmpM1Roster){0};
    incoming_count = outgoing_count = 0;
    local_position = (SwmpPosition){0};
    memset(name_anchors, 0, sizeof name_anchors);
    local_gear = (SwmpGearSet){0};
    environment_valid = false;
    memset(notices, 0, sizeof notices);
    next_notice = 0;
    command = (Command){0};
    stop_requested = false;
    pthread_mutex_unlock(&view_lock);
}

RT_ON_RESET(multiplayer_reset) { swmp_m1_shutdown(); }

void swmp_m1_set_enabled(bool enabled) {
    pthread_mutex_lock(&view_lock);
    settings_multiplayer_set(enabled);
    view.enabled = enabled;
    if (!enabled) {
        // Hide admitted peers immediately. The window thread closes the session before processing another action,
        // even if a menu turns multiplayer back on before the next poll.
        if (roster.lobby_generation)
            add_notice(SWMP_NOTICE_LOCAL_LEFT, NULL, plat_now_ns() / UINT64_C(1000000));
        view = (SwmpM1View){.supported = view.supported};
        roster = (SwmpM1Roster){0};
        incoming_count = outgoing_count = 0;
        incoming_hit_count = outgoing_hit_count = 0;
        incoming_player_hit_count = outgoing_player_hit_count = 0;
        incoming_horse_hit_count = outgoing_horse_hit_count = 0;
        enemies_valid = horses_valid = enemy_poses_valid = false;
        local_position = (SwmpPosition){0};
        memset(name_anchors, 0, sizeof name_anchors);
        local_gear = (SwmpGearSet){0};
        environment_valid = false;
        command = (Command){0};
        stop_requested = true;
    }
    pthread_mutex_unlock(&view_lock);
}

SwmpM1View swmp_m1_view(void) {
    pthread_mutex_lock(&view_lock);
    SwmpM1View snapshot = view;
    pthread_mutex_unlock(&view_lock);
    return snapshot;
}

SwmpM1Roster swmp_m1_roster(void) {
    pthread_mutex_lock(&view_lock);
    SwmpM1Roster snapshot = roster;
    pthread_mutex_unlock(&view_lock);
    return snapshot;
}

void swmp_m1_publish_state(uint64_t generation, const SwmpPlayerSnapshot *position,
                           SwmpGearSet gear, const SwmpEnvironment *environment, uint64_t now_ms) {
    pthread_mutex_lock(&view_lock);
    if (generation && generation == roster.lobby_generation) {
        local_position = (SwmpPosition){.snapshot = *position, .received_at = now_ms};
        local_gear = gear;
        environment_valid = environment != NULL;
        if (environment) local_environment = *environment;
    }
    pthread_mutex_unlock(&view_lock);
}

void swmp_m1_publish_name_anchors(uint64_t generation, const SwmpNameAnchor anchors[SWMP_MAX_PEERS]) {
    pthread_mutex_lock(&view_lock);
    if (generation && generation == roster.lobby_generation)
        memcpy(name_anchors, anchors, sizeof name_anchors);
    pthread_mutex_unlock(&view_lock);
}

static void indicator_screen_point(const OutScale *output, float x, float y, float point[2]) {
    point[0] = output->vx + output->vw * ((0.5 + 0.5 * x) - output->crop[0]) / output->crop[2];
    point[1] = output->vy + output->vh * ((0.5 - 0.5 * y) - output->crop[1]) / output->crop[3];
}

SwmpIndicatorOverlay swmp_m1_indicator_overlay(const OutScale *output, const float world_to_clip[16]) {
    SwmpIndicatorOverlay overlay = {0};
    if (!settings_multiplayer_enabled()) return overlay;
    uint32_t area = game_place_area_id();
    if (!area || framepace_loading_ui() || framepace_title_ui()) return overlay;

    float map_view[3], mini_view[6], mini_mask[3];
    bool menu = framepace_menu_ui();
    bool gameplay = !menu && !framepace_map_ui() && !framepace_dialogue_ui() && !framepace_in_event();
    overlay.map = menu && ui_layout_world_map_view(map_view);
    bool minimap = gameplay && area == GAME_PLACE_MAIN_FIELD_AREA && ui_layout_minimap_view(mini_view, mini_mask);
    bool names = gameplay && world_to_clip && settings_multiplayer_show_names();
    if (!overlay.map && !gameplay) return overlay;
    uint32_t displayed_area = overlay.map ? GAME_PLACE_MAIN_FIELD_AREA : area;

    float clip_x = 1.0f, clip_y = 1.0f;
    float layout_x = 640 * fmax(1, output->shape), layout_y = 360 / fmin(1, output->shape);
    if (overlay.map) {
        clip_x = 632 / layout_x;
        clip_y = (280 + output_map_extra_y()) / layout_y;
    }
    indicator_screen_point(output, -clip_x, clip_y, overlay.clip);
    indicator_screen_point(output, clip_x, -clip_y, overlay.clip + 2);

    uint64_t now = plat_now_ns() / UINT64_C(1000000);
    pthread_mutex_lock(&view_lock);
    if (!roster.lobby_generation || local_position.snapshot.area_id != area || !swmp_position_fresh(&local_position, now)) {
        pthread_mutex_unlock(&view_lock);
        return overlay;
    }
    for (unsigned peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        uint64_t generation = roster.remotes.generation[peer];
        const SwmpPosition *position = &roster.positions[peer];
        const SwmpPlayerSnapshot *sample = &position->snapshot;
        if (!generation || sample->area_id != displayed_area || sample->phase_id != local_position.snapshot.phase_id ||
            !swmp_position_fresh(position, now)) continue;

        if (minimap) {
            float wx = sample->position_mm[0] * 0.001f, wz = sample->position_mm[2] * 0.001f;
            float dx = mini_view[0] * wx + mini_view[1] * wz + mini_view[2];
            float dy = mini_view[3] * wx + mini_view[4] * wz + mini_view[5];
            float rim = mini_mask[2] - 8.0f;
            if (rim > 0 && dx * dx + dy * dy < rim * rim) {
                float hud = g_settings.hud_size / 100.0f;
                float x = 640 + hud * (mini_mask[0] + dx - 640);
                float y = -360 + hud * (mini_mask[1] + dy + 360);
                if (g_settings.hud_edges) y -= layout_y - 360;
                indicator_screen_point(output, x / layout_x, y / layout_y, overlay.minimap_points[peer]);
                overlay.minimap_visible |= 1u << peer;
            }
        }

        float x, y;
        if (overlay.map) {
            // Positive world Z is south, opposite to the native layout's up axis.
            x = (map_view[0] + map_view[2] * (sample->position_mm[0] * 0.001f)) / layout_x;
            y = (map_view[1] - map_view[2] * (sample->position_mm[2] * 0.001f)) / layout_y;
        } else if (names) {
            const SwmpNameAnchor *anchor = &name_anchors[peer];
            if (anchor->generation != generation) continue;
            const float *p = anchor->above_head, *m = world_to_clip;
            float w = m[12] * p[0] + m[13] * p[1] + m[14] * p[2] + m[15];
            if (!(w > 0.01f)) continue;
            x = (m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3]) / w;
            y = (m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7]) / w;
        } else continue;
        if (!(fabsf(x) < clip_x && fabsf(y) < clip_y)) continue;
        indicator_screen_point(output, x, y, overlay.points[peer]);
        memcpy(overlay.names[peer], view.session.peers[peer].name, SWMP_PLAYER_NAME_SIZE);
        overlay.visible |= 1u << peer;
    }
    pthread_mutex_unlock(&view_lock);
    return overlay;
}

int rt_mp_environment_during_pause(void) {
    if (!settings_multiplayer_sync_environment() || (!framepace_menu_ui() && !framepace_quick_ui()) ||
        framepace_in_event() || framepace_loading_ui())
        return 0;

    // The world update runs for a connected host even if a peer has no current position.
    pthread_mutex_lock(&view_lock);
    bool connected = false;
    if (roster.host) {
        for (unsigned i = 0; i < SWMP_MAX_PEERS; i++)
            connected |= roster.remotes.generation[i] != 0;
    }
    pthread_mutex_unlock(&view_lock);
    return connected;
}

bool swmp_m1_weather(SwmpEnvironment *state) {
    if (!settings_multiplayer_sync_environment()) return false;
    uint32_t area = game_place_area_id();
    uint64_t now = plat_now_ns() / UINT64_C(1000000);
    pthread_mutex_lock(&view_lock);
    const SwmpHostEnvironment *e = &roster.environment;
    bool active = roster.lobby_generation && !roster.host && area && e->area_id == area &&
        area == local_position.snapshot.area_id &&
        e->state.weather < SWMP_WEATHER_TYPES && now - e->received_at < SWMP_POSITION_TIMEOUT_MS &&
        swmp_position_fresh(&local_position, now);
    if (active && state) *state = e->state;
    pthread_mutex_unlock(&view_lock);
    return active;
}

bool swmp_m1_can(const SwmpM1View *v, SwmpM1Action action) {
    if (!v->enabled || !v->supported) return false;
    bool offline = v->session.state == SWMP_SESSION_OFFLINE && !v->joining;
    if (action == SWMP_M1_LEAVE) return !offline || v->pending;
    if (v->pending) return false;
    bool host = v->session.role == SWMP_ROLE_HOST;
    switch (action) {
    case SWMP_M1_HOST:
    case SWMP_M1_JOIN: return offline;
    case SWMP_M1_START: return host && v->session.state == SWMP_SESSION_LOBBY;
    case SWMP_M1_NEW_INVITE: return host && v->direct != SWMP_DIRECT_PREPARING &&
                                   swmp_session_peer_count(&v->session) < SWMP_MAX_PEERS;
    case SWMP_M1_COPY: return v->direct == SWMP_DIRECT_INVITE ||
                              (v->joining && v->direct == SWMP_DIRECT_REPLY);
    case SWMP_M1_PASTE_REPLY: return host && v->direct == SWMP_DIRECT_INVITE;
    default: return false;
    }
}

void swmp_m1_submit(SwmpM1Action action, const char *name) {
    pthread_mutex_lock(&view_lock);
    if (swmp_m1_can(&view, action)) {
        view.pending = true;
        command.action = action;
        snprintf(command.name, sizeof command.name, "%s", name ? name : "");
    }
    pthread_mutex_unlock(&view_lock);
}

void swmp_m1_update(void) {
    pthread_mutex_lock(&view_lock);
    bool enabled = view.enabled && view.supported;
    bool stop = stop_requested;
    stop_requested = false;
    Command pending = command;
    SwmpPosition sample = local_position;
    SwmpGearSet gear = local_gear;
    SwmpEnvironment environment = local_environment;
    bool send_environment = environment_valid && settings_multiplayer_sync_environment();
    uint64_t sample_lobby = roster.lobby_generation;
    SwmpPickup pickups[SWMP_PICKUP_QUEUE];
    unsigned pickup_count = outgoing_count;
    memcpy(pickups, outgoing_pickups, pickup_count * sizeof *pickups);
    outgoing_count = 0;
    SwmpEnemyTable enemies = local_enemies;
    bool send_enemies = enemies_valid && settings_multiplayer_sync_enemies();
    bool send_level = level_valid && settings_multiplayer_sync_enemies();
    float level[3];
    memcpy(level, local_level, sizeof level);
    SwmpEnemyHit hits[SWMP_ENEMY_HIT_QUEUE];
    unsigned hit_count = outgoing_hit_count;
    memcpy(hits, outgoing_hits, hit_count * sizeof *hits);
    outgoing_hit_count = 0;
    SwmpPlayerHit player_hits[SWMP_PLAYER_HIT_QUEUE];
    unsigned player_hit_count = outgoing_player_hit_count;
    memcpy(player_hits, outgoing_player_hits, player_hit_count * sizeof *player_hits);
    outgoing_player_hit_count = 0;
    SwmpHorseTable horses = local_horses;
    bool send_horses = horses_valid;
    static SwmpEnemyPoseTable enemy_poses;  // the lobby thread's
    enemy_poses = local_enemy_poses;
    bool send_enemy_poses = enemy_poses_valid;
    SwmpHorseHit horse_hits[SWMP_HORSE_HIT_QUEUE];
    unsigned horse_hit_count = outgoing_horse_hit_count;
    memcpy(horse_hits, outgoing_horse_hits, horse_hit_count * sizeof *horse_hits);
    outgoing_horse_hit_count = 0;
    command = (Command){0};
    pthread_mutex_unlock(&view_lock);

    if (stop) {
        stop_transport();
        memset(&lobby, 0, sizeof lobby);
        clipboard_error = false;
    }
    if (!enabled) return;

    uint64_t now = plat_now_ns() / UINT64_C(1000000);
    if (direct) swmp_direct_update(direct, now);
    if (pending.action) clipboard_error = false;

    bool new_lobby = false;
    if (pending.action == SWMP_M1_HOST || pending.action == SWMP_M1_JOIN) {
        if (start_transport()) {
            if (pending.action == SWMP_M1_HOST) {
                uint64_t session_id;
                if (!swmp_random_bytes(&session_id, sizeof session_id) || !session_id)
                    snprintf(lobby.error, sizeof lobby.error, "Could not generate a session ID");
                else
                    new_lobby = swmp_lobby_host(&lobby, &compatibility, pending.name, NULL, session_id);
            } else {
                char *invite = SDL_GetClipboardText();
                new_lobby = swmp_lobby_join(&lobby, &compatibility, pending.name, NULL, invite, now);
                clipboard_error = !new_lobby;
                SDL_free(invite);
            }
        } else {
            snprintf(lobby.error, sizeof lobby.error, "Direct multiplayer is unavailable");
        }
    } else if (pending.action == SWMP_M1_LEAVE) {
        reply_connection = 0;
        if (rtc) swmp_lobby_leave(&lobby);
        else memset(&lobby, 0, sizeof lobby);
    } else if (pending.action == SWMP_M1_START && rtc) {
        swmp_lobby_start(&lobby);
    } else if (pending.action == SWMP_M1_NEW_INVITE) {
        lobby.error[0] = 0;
        reply_connection = 0;
        swmp_direct_new_invite(direct);
    } else if (pending.action == SWMP_M1_COPY) {
        const char *message = swmp_direct_message(direct);
        clipboard_error = !message || !SDL_SetClipboardText(message);
    } else if (pending.action == SWMP_M1_PASTE_REPLY) {
        char *reply = SDL_GetClipboardText();
        reply_connection = swmp_direct_accept_reply(direct, reply);
        clipboard_error = !reply_connection;
        if (reply_connection) LOG("[multiplayer] reply applied, waiting for peer\n");
        SDL_free(reply);
    }
    if (new_lobby && !++lobby_generation) ++lobby_generation;
    if (rtc) {
        swmp_webrtc_expire(rtc, now);
        bool waiting_welcome = lobby.waiting_welcome;
        swmp_lobby_poll(&lobby, now);
        SwmpPlayerSnapshot position = {0};
        // The host's option decides for everyone. Its position batches carry it to the clients.
        if (lobby.session.role == SWMP_ROLE_HOST) {
            lobby.pvp = settings_multiplayer_pvp();
            // So are its enemies' ranks, while enemies are synced.
            lobby.level_valid = send_level;
            memcpy(lobby.level, level, sizeof lobby.level);
        }
        if (sample_lobby == lobby_generation && swmp_position_fresh(&sample, now)) {
            position = sample.snapshot;
            swmp_lobby_set_equipment(&lobby, gear);
        }
        swmp_lobby_send_state(&lobby, &position, send_environment ? &environment : NULL, now);
        if (sample_lobby && sample_lobby == lobby_generation)
            for (unsigned i = 0; i < pickup_count; i++)
                swmp_lobby_send_pickup(&lobby, &pickups[i], now);
        if (sample_lobby && sample_lobby == lobby_generation) {
            if (send_enemies) swmp_lobby_send_enemies(&lobby, &enemies, now);
            for (unsigned i = 0; i < hit_count; i++) swmp_lobby_send_enemy_hit(&lobby, &hits[i]);
            for (unsigned i = 0; i < player_hit_count; i++) swmp_lobby_send_player_hit(&lobby, &player_hits[i]);
            for (unsigned i = 0; i < horse_hit_count; i++) swmp_lobby_send_horse_hit(&lobby, &horse_hits[i]);
        }
        swmp_lobby_send_horses(&lobby, send_horses && sample_lobby == lobby_generation ? &horses : NULL, now);
        swmp_lobby_send_enemy_poses(&lobby, send_enemy_poses && sample_lobby == lobby_generation ? &enemy_poses : NULL, now);
        if (lobby.joining && lobby.waiting_welcome && !waiting_welcome)
            LOG("[multiplayer] lobby handshake sent, waiting for host\n");
        if (reply_connection && !swmp_webrtc_has_link(rtc, reply_connection)) {
            snprintf(lobby.error, sizeof lobby.error, "Peer connection ended before lobby admission");
            reply_connection = 0;
        }
        for (size_t i = 0; reply_connection && i < SWMP_LOBBY_LINKS; i++) {
            const SwmpLobbyLink *link = &lobby.links[i];
            if (link->connection == reply_connection && link->peer != SWMP_UNASSIGNED_PEER)
                reply_connection = 0;
        }
    }

    SwmpM1Roster admitted = {0};
    if (lobby.session.state == SWMP_SESSION_LOBBY || lobby.session.state == SWMP_SESSION_PLAYING) {
        admitted.lobby_generation = lobby_generation;
        admitted.remotes = swmp_session_remote_roster(&lobby.session);
        admitted.environment = lobby.environment;
        admitted.enemies = lobby.enemies;
        memcpy(admitted.client_enemies, lobby.client_enemies, sizeof admitted.client_enemies);
        admitted.local_peer = lobby.session.local_peer;
        admitted.host = lobby.session.role == SWMP_ROLE_HOST;
        admitted.pvp = lobby.pvp;
        admitted.level_valid = lobby.level_valid && lobby.session.role != SWMP_ROLE_HOST;
        memcpy(admitted.level, lobby.level, sizeof admitted.level);
        memcpy(admitted.horses, lobby.horses, sizeof admitted.horses);
        memcpy(admitted.enemy_poses, lobby.enemy_poses, sizeof admitted.enemy_poses);
        memcpy(admitted.positions, lobby.positions, sizeof admitted.positions);
        memcpy(admitted.equipment, lobby.equipment, sizeof admitted.equipment);
    }
    pthread_mutex_lock(&view_lock);
    if (stop_requested) {
        pthread_mutex_unlock(&view_lock);
        return;
    }
    bool failed = lobby.error[0] != 0;
    bool new_error = failed && (!view.failed || pending.action);
    size_t before = swmp_session_peer_count(&view.session);
    size_t after = swmp_session_peer_count(&lobby.session);
    view.pending = command.action != 0;
    view.joining = lobby.joining;
    view.awaiting_peer = reply_connection != 0;
    view.session = lobby.session;
    view.rejection = lobby.rejection;
    view.failed = failed;
    view.direct = lobby.joining && lobby.waiting_welcome ? SWMP_DIRECT_IDLE : swmp_direct_state(direct);
    view.clipboard_error = clipboard_error;
    view.health_known = 0;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const SwmpPosition *p = &admitted.positions[peer];
        if (swmp_position_fresh(p, now) && (p->snapshot.health_q4 || (p->snapshot.flags & SWMP_PLAYER_DEAD))) {
            view.health_q4[peer] = p->snapshot.health_q4;
            view.health_known |= 1u << peer;
        }
    }
    if (roster.lobby_generation != admitted.lobby_generation) {
        if (!admitted.lobby_generation) add_notice(SWMP_NOTICE_LOCAL_LEFT, NULL, now);
        local_position = (SwmpPosition){0};
        memset(name_anchors, 0, sizeof name_anchors);
        local_gear = (SwmpGearSet){0};
        environment_valid = level_valid = false;
    }
    if (roster.lobby_generation != admitted.lobby_generation) {
        incoming_count = outgoing_count = 0;
        incoming_hit_count = outgoing_hit_count = 0;
        incoming_player_hit_count = outgoing_player_hit_count = 0;
        incoming_horse_hit_count = outgoing_horse_hit_count = 0;
        enemies_valid = horses_valid = enemy_poses_valid = false;
    }
    roster = admitted;
    pthread_mutex_unlock(&view_lock);
    if (before != after) LOG("[multiplayer] lobby peers: %zu\n", after);
    if (new_error) {
        // Rejection text crosses the wire. Use the reason code for logging and UI in that case.
        if (lobby.rejection) LOG("[multiplayer] join rejected (%d)\n", lobby.rejection);
        else LOG("[multiplayer] %s\n", lobby.error);
    }
    if (lobby.session.state == SWMP_SESSION_OFFLINE && !lobby.joining) stop_transport();
}
// Settings (savagewind.ini). Read by the window, guest and render threads.
static atomic_bool multiplayer_enabled;
static atomic_bool multiplayer_sync_environment = true;
static atomic_bool multiplayer_sync_enemies = true;
static atomic_bool multiplayer_show_names = true;
static atomic_bool multiplayer_pvp;
static char multiplayer_name[SWMP_PLAYER_NAME_SIZE] = "Link";  // (the F1 page edits it on the window thread)

bool settings_multiplayer_enabled(void) { return atomic_load(&multiplayer_enabled); }
void settings_multiplayer_set(bool enabled) { atomic_store(&multiplayer_enabled, enabled); }
bool settings_multiplayer_sync_environment(void) { return atomic_load(&multiplayer_sync_environment); }
void settings_multiplayer_set_sync_environment(bool enabled) { atomic_store(&multiplayer_sync_environment, enabled); }
bool settings_multiplayer_sync_enemies(void) { return atomic_load(&multiplayer_sync_enemies); }
void settings_multiplayer_set_sync_enemies(bool enabled) { atomic_store(&multiplayer_sync_enemies, enabled); }
bool settings_multiplayer_pvp(void) { return atomic_load(&multiplayer_pvp); }
void settings_multiplayer_set_pvp(bool enabled) { atomic_store(&multiplayer_pvp, enabled); }
bool settings_multiplayer_show_names(void) { return atomic_load(&multiplayer_show_names); }
void settings_multiplayer_set_show_names(bool enabled) { atomic_store(&multiplayer_show_names, enabled); }
char *settings_multiplayer_name(void) { return multiplayer_name; }

static bool ext_setting_load(const char *key, const char *value) {
    if (!strcmp(key, "multiplayer")) settings_multiplayer_set(atoi(value) != 0);
    else if (!strcmp(key, "multiplayer_sync_environment")) settings_multiplayer_set_sync_environment(atoi(value) != 0);
    else if (!strcmp(key, "multiplayer_sync_enemies")) settings_multiplayer_set_sync_enemies(atoi(value) != 0);
    else if (!strcmp(key, "multiplayer_pvp")) settings_multiplayer_set_pvp(atoi(value) != 0);
    else if (!strcmp(key, "multiplayer_show_names")) settings_multiplayer_set_show_names(atoi(value) != 0);
    else if (!strcmp(key, "multiplayer_name")) snprintf(multiplayer_name, sizeof multiplayer_name, "%s", value);
    else return false;
    return true;
}

static void ext_settings_save(FILE *f) {
    fprintf(f, "multiplayer = %d\n", settings_multiplayer_enabled());
    fprintf(f, "multiplayer_sync_environment = %d\n", settings_multiplayer_sync_environment());
    fprintf(f, "multiplayer_sync_enemies = %d\n", settings_multiplayer_sync_enemies());
    fprintf(f, "multiplayer_pvp = %d\n", settings_multiplayer_pvp());
    fprintf(f, "multiplayer_show_names = %d\n", settings_multiplayer_show_names());
    if (multiplayer_name[0]) fprintf(f, "multiplayer_name = %s\n", multiplayer_name);
}

// The overlay draws while a lobby is admitted or a join/leave notice is up; the camera only for overhead names.
static bool overlay_active(void) {
    if (!settings_multiplayer_enabled()) return false;
    pthread_mutex_lock(&view_lock);
    bool lobby = roster.lobby_generation != 0;
    pthread_mutex_unlock(&view_lock);
    return lobby || swmp_m1_notices(NULL);
}

static bool overlay_camera(void) { return settings_multiplayer_show_names() && overlay_active(); }
static bool fonts_wanted(void) { return settings_multiplayer_enabled() && settings_multiplayer_show_names(); }
static bool weather_owned(void) { return swmp_m1_weather(NULL); }

// The runtime reaches multiplayer only through these (runtime/ext.h).
RT_EXTENSION(g_multiplayer_ext) = {
    .name = "multiplayer",
    .boot = swmp_m1_boot,
    .window_tick = swmp_m1_update,
    .shutdown = swmp_m1_shutdown,
    .setting_load = ext_setting_load,
    .settings_save = ext_settings_save,
    .romfs_build = swmp_romfs_build,
    .overlay_camera = overlay_camera,
    .overlay_active = overlay_active,
    .overlay_draw = multiplayer_overlay_draw,
    .fonts_wanted = fonts_wanted,
    .fonts_add = multiplayer_fonts_add,
    .page_name = "Multiplayer",
    .page_icon = "\xef\x83\x80",  // (FontAwesome users: runtime/ui/ui_theme.h ICON_USERS)
    .page_draw = multiplayer_page_draw,
    .weather_owned = weather_owned,
};
#else
int rt_mp_environment_during_pause(void) { return 0; }
// The generated game code calls these where the multiplayer sites were found (tools/patches.py mp_weather_*).
typedef struct Cpu Cpu;
int rt_mp_weather_current(Cpu *cpu) { (void)cpu; return -1; }
int rt_mp_weather_icon(Cpu *cpu) { (void)cpu; return -1; }
void rt_mp_weather_refresh(Cpu *cpu, uint64_t hud) { (void)cpu, (void)hud; }
#endif
