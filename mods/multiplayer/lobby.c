#include "lobby.h"

#include <stdio.h>
#include <string.h>

// The first byte of a position batch. Only the host sets it: its environment follows, and its PvP option.
enum { STATE_ENVIRONMENT = 1u << 0, STATE_PVP = 1u << 1, STATE_LEVEL = 1u << 2 };

static bool level_points_valid(const float level[3]) {
    for (unsigned i = 0; i < 3; i++)
        if (!(level[i] >= 0 && level[i] <= SWMP_LEVEL_POINTS_MAX)) return false;
    return true;
}

void swmp_lobby_init(SwmpLobby *l, SwmpTransport transport) {
    *l = (SwmpLobby){.transport = transport};
    swmp_session_init(&l->session);
}

void swmp_lobby_leave(SwmpLobby *l) {
    SwmpTransport transport = l->transport;
    void (*peer_changed)(const char *, bool, uint64_t) = l->peer_changed;
    void (*pickup_received)(const SwmpPickup *) = l->pickup_received;
    void (*enemy_hit_received)(const SwmpEnemyHit *) = l->enemy_hit_received;
    void (*player_hit_received)(const SwmpPlayerHit *) = l->player_hit_received;
    void (*horse_hit_received)(const SwmpHorseHit *) = l->horse_hit_received;
    if (transport.stop) transport.stop(transport.context);
    swmp_lobby_init(l, transport);
    l->peer_changed = peer_changed;
    l->pickup_received = pickup_received;
    l->enemy_hit_received = enemy_hit_received;
    l->player_hit_received = player_hit_received;
    l->horse_hit_received = horse_hit_received;
}

static void fail(SwmpLobby *l, SwmpRejectCode code, const char *reason) {
    char error[SWMP_TRANSPORT_ERROR_SIZE] = {0};
    snprintf(error, sizeof error, "%s", reason);
    swmp_lobby_leave(l);
    l->rejection = code;
    memcpy(l->error, error, sizeof l->error);
}

static bool prepare(SwmpLobby *l, const SwmpCompatibility *c, const char *name) {
    if (l->joining || l->session.state != SWMP_SESSION_OFFLINE) return false;
    l->rejection = SWMP_REJECT_NONE;
    l->error[0] = 0;
    if (!c || c->protocol != SWMP_PROTOCOL_VERSION ||
        (c->required_features & ~c->features) || !swmp_player_name_valid(name)) {
        snprintf(l->error, sizeof l->error, "Invalid lobby configuration");
        return false;
    }
    const SwmpTransport *t = &l->transport;
    if (!t->start_host || !t->start_join || !t->poll || !t->send || !t->disconnect || !t->stop) {
        snprintf(l->error, sizeof l->error, "Lobby transport is unavailable");
        return false;
    }
    l->compatibility = *c;
    strcpy(l->name, name);
    return true;
}

bool swmp_lobby_host(SwmpLobby *l, const SwmpCompatibility *c, const char *name,
                    const char *url, uint64_t id) {
    if (!prepare(l, c, name)) return false;
    if (!id) {
        snprintf(l->error, sizeof l->error, "Invalid session ID");
        return false;
    }
    SwmpTransport *t = &l->transport;
    if (!t->start_host(t->context, url, l->error, sizeof l->error)) return false;
    l->features = c->features;
    return swmp_session_host(&l->session, id, l->name);
}

bool swmp_lobby_join(SwmpLobby *l, const SwmpCompatibility *c, const char *name,
                    const char *url, const char *invite, uint64_t now) {
    if (!prepare(l, c, name)) return false;
    SwmpTransport *t = &l->transport;
    if (!t->start_join(t->context, url, invite, l->error, sizeof l->error)) return false;
    l->joining = true;
    l->join_started_at = now;
    return true;
}

static bool send_control(SwmpLobby *l, const SwmpLobbyLink *link, SwmpMessageType type, const SwmpControl *msg) {
    uint8_t packet[SWMP_PACKET_HEADER_SIZE + SWMP_CONTROL_MAX_SIZE];
    size_t size;
    if (!swmp_control_encode(packet + SWMP_PACKET_HEADER_SIZE, SWMP_CONTROL_MAX_SIZE, &size, type, msg))
        return false;
    SwmpSession *s = &l->session;
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION,
        .type = (uint8_t)type,
        .payload_size = (uint32_t)size,
        .session_id = s->session_id,
        .sender_peer = s->local_peer,
        .channel = SWMP_CHANNEL_CONTROL,
        .tick = l->roster_epoch,
    };
    if (type != SWMP_MSG_HELLO && !swmp_session_next_sequence(s, SWMP_CHANNEL_CONTROL, &h.sequence))
        return false;
    size += SWMP_PACKET_HEADER_SIZE;
    return swmp_packet_encode(packet, size, &h) == SWMP_PACKET_OK &&
           l->transport.send(l->transport.context, link->connection, SWMP_CHANNEL_CONTROL, packet, size);
}

static SwmpLobbyLink *find_link(SwmpLobby *l, SwmpConnection connection) {
    if (!connection) return NULL;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++)
        if (l->links[i].connection == connection) return &l->links[i];
    return NULL;
}

static void close_link(SwmpLobby *l, SwmpLobbyLink *link) {
    link->closing = true;
    l->transport.disconnect(l->transport.context, link->connection);
}

static bool send_pickup(SwmpLobby *l, uint8_t peer, const SwmpPickup *pickup) {
    if (peer == l->session.local_peer) {
        if (l->pickup_received) l->pickup_received(pickup);
        return true;
    }
    SwmpControl msg = {.pickup = *pickup};
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer == peer)
            return send_control(l, link, SWMP_MSG_ITEM_PICKUP, &msg);
    }
    return false;
}

static bool pickup_in_range(const SwmpLobby *l, const SwmpPickup *pickup, uint64_t now) {
    const SwmpPosition *owner = &l->positions[pickup->owner], *collector = &l->positions[pickup->collector];
    const SwmpItemPose *item = &owner->snapshot.items[pickup->slot];
    if (!swmp_position_fresh(owner, now) || !swmp_position_fresh(collector, now) ||
        owner->snapshot.area_id != collector->snapshot.area_id ||
        owner->snapshot.phase_id != collector->snapshot.phase_id ||
        !item->collectible || item->instance != pickup->instance || item->model != pickup->model) return false;
    double squared = 0;
    for (unsigned axis = 0; axis < 3; axis++) {
        double delta = (double)owner->snapshot.position_mm[axis] + item->offset_cm[axis] * 10 -
            collector->snapshot.position_mm[axis];
        squared += delta * delta;
    }
    return squared <= 3500.0 * 3500.0;
}

static bool route_pickup(SwmpLobby *l, SwmpPickup pickup, uint8_t source, uint64_t now) {
    bool request = pickup.result == SWMP_PICKUP_REQUEST;
    if (source != (request ? pickup.collector : pickup.owner) ||
        !swmp_session_peer(&l->session, pickup.collector) ||
        !swmp_session_peer(&l->session, pickup.owner)) return false;
    if (request && !pickup_in_range(l, &pickup, now)) {
        pickup.result = SWMP_PICKUP_DENIED;
        request = false;
    }
    return send_pickup(l, request ? pickup.owner : pickup.collector, &pickup);
}

bool swmp_lobby_send_pickup(SwmpLobby *l, const SwmpPickup *pickup, uint64_t now) {
    uint8_t data[SWMP_PICKUP_SIZE];
    size_t size;
    SwmpControl msg = {.pickup = *pickup};
    if (!swmp_control_encode(data, sizeof data, &size, SWMP_MSG_ITEM_PICKUP, &msg)) return false;
    if (l->session.role == SWMP_ROLE_HOST)
        return route_pickup(l, *pickup, l->session.local_peer, now);
    return l->session.role == SWMP_ROLE_CLIENT && send_pickup(l, SWMP_HOST_PEER, pickup);
}

static void broadcast(SwmpLobby *l, SwmpMessageType type, const SwmpControl *msg, uint8_t except) {
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (!link->connection || link->closing || link->peer == SWMP_UNASSIGNED_PEER || link->peer == except)
            continue;
        if (!send_control(l, link, type, msg)) close_link(l, link);
    }
}

static void connected(SwmpLobby *l, const SwmpTransportEvent *event, uint64_t now) {
    if (!event->connection || find_link(l, event->connection)) return;
    // A client has a single authenticated route to the host.
    if (l->session.role != SWMP_ROLE_HOST && (!l->joining || l->links[0].connection)) {
        l->transport.disconnect(l->transport.context, event->connection);
        return;
    }
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (link->connection) continue;
        *link = (SwmpLobbyLink){.connection = event->connection, .connected_at = now, .peer = SWMP_UNASSIGNED_PEER};
        memcpy(link->binding, event->binding, sizeof link->binding);
        if (l->joining) {
            l->waiting_welcome = true;
            l->join_started_at = now;
            SwmpControl msg = {.hello.compatibility = l->compatibility};
            memcpy(msg.hello.binding, link->binding, sizeof msg.hello.binding);
            strcpy(msg.hello.name, l->name);
            if (!send_control(l, link, SWMP_MSG_HELLO, &msg))
                fail(l, SWMP_REJECT_NONE, "Could not send lobby handshake");
        }
        return;
    }
    l->transport.disconnect(l->transport.context, event->connection);
}

static bool remove_peer(SwmpLobby *l, uint8_t id, uint64_t now) {
    const SwmpPeer *peer = swmp_session_peer(&l->session, id);
    if (!peer) return false;
    SwmpPeer departed = *peer;
    if (!swmp_session_remove_peer(&l->session, id)) return false;
    l->positions[id] = (SwmpPosition){0};
    l->equipment[id] = (SwmpEquipment){0};
    l->client_enemies[id] = (SwmpHostEnemies){0};
    l->horses[id] = (SwmpPeerHorses){0};
    l->enemy_poses[id] = (SwmpPeerEnemyPoses){0};
    if (l->peer_changed) l->peer_changed(departed.name, false, now);
    return true;
}

static void disconnected(SwmpLobby *l, SwmpLobbyLink *link, uint64_t now) {
    if (!link) return;
    uint8_t peer = link->peer;
    *link = (SwmpLobbyLink){0};
    if (l->session.role != SWMP_ROLE_HOST) {
        const SwmpPeer *host = swmp_session_peer(&l->session, peer);
        if (host && l->peer_changed) l->peer_changed(host->name, false, now);
        fail(l, SWMP_REJECT_NONE, "Host disconnected");
    } else if (remove_peer(l, peer, now)) {
        ++l->roster_epoch;
        SwmpControl msg = {.peer.id = peer};
        broadcast(l, SWMP_MSG_PEER_LEFT, &msg, SWMP_UNASSIGNED_PEER);
    }
}

static SwmpRejectCode compatibility(const SwmpCompatibility *host, const SwmpCompatibility *client) {
    if (host->protocol != client->protocol) return SWMP_REJECT_PROTOCOL;
    if (memcmp(host->mod_version, client->mod_version, sizeof host->mod_version) ||
        memcmp(host->game_version, client->game_version, sizeof host->game_version) ||
        memcmp(host->savage_build, client->savage_build, sizeof host->savage_build) ||
        memcmp(host->game_build, client->game_build, sizeof host->game_build))
        return SWMP_REJECT_BUILD;
    if ((host->required_features & ~client->features) || (client->required_features & ~host->features))
        return SWMP_REJECT_FEATURES;
    return SWMP_REJECT_NONE;
}

static void reject(SwmpLobby *l, SwmpLobbyLink *link, SwmpRejectCode code, const char *text) {
    SwmpControl msg = {.reject.code = code};
    snprintf(msg.reject.text, sizeof msg.reject.text, "%s", text);
    // Let the response reach the client. Its own stop or the handshake deadline closes the link.
    if (!send_control(l, link, SWMP_MSG_REJECT, &msg)) close_link(l, link);
    link->closing = true;
}

static void hello(SwmpLobby *l, SwmpLobbyLink *link, const SwmpControl *m, uint64_t now) {
    static const char *const reasons[] = {
        [SWMP_REJECT_PROTOCOL] = "Incompatible multiplayer protocol",
        [SWMP_REJECT_BUILD] = "Incompatible game, Savage Wind, or mod build",
        [SWMP_REJECT_FEATURES] = "Required multiplayer features are unavailable",
    };
    if (memcmp(link->binding, m->hello.binding, sizeof link->binding)) {
        reject(l, link, SWMP_REJECT_INVALID, "Invalid lobby connection binding");
        return;
    }
    SwmpRejectCode code = compatibility(&l->compatibility, &m->hello.compatibility);
    if (code != SWMP_REJECT_NONE) {
        reject(l, link, code, reasons[code]);
        return;
    }
    SwmpSession *s = &l->session;
    int peer = swmp_session_add_peer(s, m->hello.name);
    if (peer < 0) {
        reject(l, link, SWMP_REJECT_FULL, "Lobby is full");
        return;
    }

    ++l->roster_epoch;
    SwmpControl welcome = {
        .welcome.local_peer = (uint8_t)peer,
        .welcome.playing = s->state == SWMP_SESSION_PLAYING,
        .welcome.features = l->features & m->hello.compatibility.features,
    };
    for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++)
        if (swmp_session_peer(s, i)) strcpy(welcome.welcome.names[i], s->peers[i].name);
    if (!send_control(l, link, SWMP_MSG_WELCOME, &welcome)) {
        swmp_session_remove_peer(s, (uint8_t)peer);
        --l->roster_epoch;
        close_link(l, link);
        return;
    }
    link->peer = (uint8_t)peer;

    // Use the membership channel so equipment cannot arrive ahead of WELCOME or PEER_JOINED.
    for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++) {
        if (!l->equipment[i].revision || !swmp_session_peer(s, i)) continue;
        SwmpControl equipment = {.equipment = {.peer = i, .state = l->equipment[i]}};
        if (!send_control(l, link, SWMP_MSG_EQUIPMENT, &equipment)) {
            close_link(l, link);
            break;
        }
    }
    SwmpControl joined = {.peer.id = (uint8_t)peer};
    strcpy(joined.peer.name, m->hello.name);
    broadcast(l, SWMP_MSG_PEER_JOINED, &joined, (uint8_t)peer);
    if (l->peer_changed) l->peer_changed(s->peers[peer].name, true, now);
}

static void welcome(SwmpLobby *l, SwmpLobbyLink *link, const SwmpPacketHeader *h, const SwmpControl *m) {
    uint8_t local = m->welcome.local_peer;
    uint32_t features = m->welcome.features;
    if (strcmp(l->name, m->welcome.names[local]) || (features & ~l->compatibility.features) ||
        (l->compatibility.required_features & ~features)) {
        fail(l, SWMP_REJECT_INVALID, "Invalid lobby welcome");
        return;
    }
    SwmpSession *s = &l->session;
    if (!swmp_session_join(s, h->session_id, l->name) ||
        !swmp_session_client_welcome(s, local, m->welcome.names[SWMP_HOST_PEER])) {
        fail(l, SWMP_REJECT_INVALID, "Invalid lobby session");
        return;
    }
    for (uint8_t i = 1; i < SWMP_MAX_PEERS; i++)
        if (i != local && m->welcome.names[i][0]) swmp_session_add_remote_peer(s, i, m->welcome.names[i]);
    if (m->welcome.playing) swmp_session_remote_start(s);
    swmp_session_receive(s, h);
    l->features = features;
    l->roster_epoch = h->tick;
    link->peer = SWMP_HOST_PEER;
    l->joining = false;
}

bool swmp_position_fresh(const SwmpPosition *position, uint64_t now) {
    return position->snapshot.area_id && now - position->received_at < SWMP_POSITION_TIMEOUT_MS;
}

void swmp_lobby_set_equipment(SwmpLobby *l, SwmpGearSet gear) {
    SwmpSession *s = &l->session;
    if (!s->session_id || l->joining || s->local_peer >= SWMP_MAX_PEERS || !swmp_gear_set_valid(gear))
        return;
    SwmpEquipment *local = &l->equipment[s->local_peer];
    if (!memcmp(local->gear.id, gear.id, sizeof gear.id) &&
        !memcmp(local->gear.armor, gear.armor, sizeof gear.armor) &&
        !memcmp(local->gear.armor_dye, gear.armor_dye, sizeof gear.armor_dye)) return;
    local->gear = gear;
    if (!++local->revision) ++local->revision;
    SwmpControl msg = {.equipment = {.peer = s->local_peer, .state = *local}};
    broadcast(l, SWMP_MSG_EQUIPMENT, &msg, SWMP_UNASSIGNED_PEER);
}

void swmp_lobby_send_position(SwmpLobby *l, const SwmpPlayerSnapshot *local, uint64_t now) {
    swmp_lobby_send_state(l, local, NULL, now);
}

void swmp_lobby_send_state(SwmpLobby *l, const SwmpPlayerSnapshot *local,
                           const SwmpEnvironment *environment, uint64_t now) {
    SwmpSession *s = &l->session;
    if (!s->session_id || l->joining || now < l->next_position_at ||
        swmp_session_peer_count(s) < 2) return;
    l->next_position_at = now + SWMP_POSITION_INTERVAL_MS;
    l->positions[s->local_peer] = (SwmpPosition){.snapshot = *local, .received_at = now};
    SwmpPlayerSnapshot *sample = &l->positions[s->local_peer].snapshot;
    sample->peer_id = s->local_peer;
    const SwmpEquipment *equipment = &l->equipment[s->local_peer];
    sample->equipment_revision = equipment->revision;
    for (unsigned slot = 0; slot < SWMP_GEAR_SLOTS; slot++)
        if (!equipment->gear.id[slot]) sample->flags &= ~swmp_gear_pose_flag(slot);
    if (!(sample->flags & SWMP_PLAYER_BOW_POSE)) {
        sample->nocked_arrow = SWMP_ARROW_NONE;
        sample->bow_animation = SWMP_BOW_ANIM_NONE;
    }
    if (!(sample->flags & SWMP_PLAYER_SHIELD_POSE)) sample->shield_animation = SWMP_SHIELD_ANIM_NONE;

    uint8_t data[SWMP_PACKET_HEADER_SIZE + 1 + SWMP_ENVIRONMENT_SIZE + SWMP_LEVEL_SIZE +
                 SWMP_MAX_PEERS * SWMP_PLAYER_SNAPSHOT_MAX_SIZE];
    uint8_t *payload = data + SWMP_PACKET_HEADER_SIZE;
    size_t size = 1;
    payload[0] = 0;
    bool host = s->role == SWMP_ROLE_HOST;
    if (host && local->area_id && swmp_environment_encode(payload + size, environment)) {
        payload[0] = STATE_ENVIRONMENT;
        size += SWMP_ENVIRONMENT_SIZE;
    }
    if (host && l->pvp) payload[0] |= STATE_PVP;
    if (host && l->level_valid && level_points_valid(l->level)) {
        payload[0] |= STATE_LEVEL;
        for (unsigned i = 0; i < 3; i++) {
            uint32_t bits;
            memcpy(&bits, &l->level[i], sizeof bits);
            for (unsigned b = 0; b < 4; b++) payload[size + i * 4 + b] = (uint8_t)(bits >> (8 * b));
        }
        size += SWMP_LEVEL_SIZE;
    }
    // Each host datagram replaces the entire state for this link. A dropped datagram or a late join
    // recovers from the next one without letting one player's sample overwrite another's in the transport.
    for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++) {
        const SwmpPosition *p = &l->positions[i];
        if ((i != s->local_peer && !host) || !swmp_position_fresh(p, now)) continue;
        size += swmp_player_snapshot_encode(payload + size, sizeof data - SWMP_PACKET_HEADER_SIZE - size,
                                            &p->snapshot);
    }
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_PLAYER_SNAPSHOT, .payload_size = (uint32_t)size,
        .session_id = s->session_id, .sender_peer = s->local_peer, .channel = SWMP_CHANNEL_STATE,
        .tick = host ? l->roster_epoch : 0,
    };
    swmp_session_next_sequence(s, SWMP_CHANNEL_STATE, &h.sequence);
    size += SWMP_PACKET_HEADER_SIZE;
    if (swmp_packet_encode(data, size, &h) != SWMP_PACKET_OK) return;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        const SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer != SWMP_UNASSIGNED_PEER)
            l->transport.send(l->transport.context, link->connection, SWMP_CHANNEL_STATE, data, size);
    }
}

// The host's table with the enemies its clients own. The clients' entries get up to half the slots, taken in turn
// from each client's nearest, and the host's own nearest fill the rest.
static void merge_client_enemies(const SwmpLobby *l, SwmpEnemyTable *out, uint64_t now) {
    const SwmpHostEnemies *tables[SWMP_MAX_PEERS];
    unsigned count = 0, total = 0, next[SWMP_MAX_PEERS] = {0};
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const SwmpHostEnemies *t = &l->client_enemies[peer];
        if (peer == l->session.local_peer || !t->received_at || now - t->received_at >= SWMP_POSITION_TIMEOUT_MS ||
            !swmp_session_peer(&l->session, peer) || !t->table.count) continue;
        tables[count++] = t;
        total += t->table.count;
    }
    unsigned reserve = total < SWMP_ENEMY_SLOTS / 2 ? total : SWMP_ENEMY_SLOTS / 2;
    if (out->count > SWMP_ENEMY_SLOTS - reserve) out->count = (uint8_t)(SWMP_ENEMY_SLOTS - reserve);
    for (bool added = true; added && out->count < SWMP_ENEMY_SLOTS;) {
        added = false;
        for (unsigned i = 0; i < count && out->count < SWMP_ENEMY_SLOTS; i++) {
            if (next[i] >= tables[i]->table.count) continue;
            out->enemies[out->count++] = tables[i]->table.enemies[next[i]++];
            added = true;
        }
    }
}

void swmp_lobby_send_enemies(SwmpLobby *l, const SwmpEnemyTable *table, uint64_t now) {
    SwmpSession *s = &l->session;
    bool host = s->role == SWMP_ROLE_HOST;
    if ((!host && s->role != SWMP_ROLE_CLIENT) || !s->session_id || now < l->next_enemies_at ||
        swmp_session_peer_count(s) < 2) return;
    // Only the enemies this peer owns.
    SwmpEnemyTable out = *table;
    if (out.count > SWMP_ENEMY_SLOTS) return;
    for (unsigned i = 0; i < out.count; i++)
        if (out.enemies[i].owner != s->local_peer) return;
    l->next_enemies_at = now + SWMP_ENEMY_INTERVAL_MS;
    if (host) merge_client_enemies(l, &out, now);
    uint8_t data[SWMP_PACKET_HEADER_SIZE + SWMP_ENEMY_TABLE_MAX_SIZE];
    size_t size = swmp_enemy_table_encode(data + SWMP_PACKET_HEADER_SIZE, SWMP_ENEMY_TABLE_MAX_SIZE, &out);
    if (!size) return;
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_ACTOR_HEALTH, .payload_size = (uint32_t)size,
        .session_id = s->session_id, .sender_peer = s->local_peer, .channel = SWMP_CHANNEL_STATE,
        .tick = host ? l->roster_epoch : 0,
    };
    swmp_session_next_sequence(s, SWMP_CHANNEL_STATE, &h.sequence);
    size += SWMP_PACKET_HEADER_SIZE;
    if (swmp_packet_encode(data, size, &h) != SWMP_PACKET_OK) return;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        const SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer != SWMP_UNASSIGNED_PEER &&
            (host || link->peer == SWMP_HOST_PEER))
            l->transport.send(l->transport.context, link->connection, SWMP_CHANNEL_STATE, data, size);
    }
}

static void enemies_packet(SwmpLobby *l, const SwmpPacketHeader *h, const uint8_t *data, uint64_t now) {
    SwmpEnemyTable table;
    bool host = l->session.role == SWMP_ROLE_HOST;
    bool sender_valid = host ? h->sender_peer != SWMP_HOST_PEER && !h->tick :
        h->sender_peer == SWMP_HOST_PEER && h->tick == l->roster_epoch;
    if (!sender_valid || !swmp_enemy_table_decode(&table, data, h->payload_size)) return;
    // A client sends only the enemies it owns.
    for (unsigned i = 0; host && i < table.count; i++)
        if (table.enemies[i].owner != h->sender_peer) return;
    if (swmp_session_receive(&l->session, h) != SWMP_RECEIVE_ACCEPT) return;
    if (host) l->client_enemies[h->sender_peer] = (SwmpHostEnemies){.table = table, .received_at = now};
    else l->enemies = (SwmpHostEnemies){.table = table, .received_at = now};
}

void swmp_lobby_send_horses(SwmpLobby *l, const SwmpHorseTable *table, uint64_t now) {
    SwmpSession *s = &l->session;
    bool host = s->role == SWMP_ROLE_HOST;
    if ((!host && s->role != SWMP_ROLE_CLIENT) || !s->session_id || l->joining || now < l->next_horses_at ||
        swmp_session_peer_count(s) < 2) return;
    l->next_horses_at = now + SWMP_POSITION_INTERVAL_MS;
    uint8_t data[SWMP_PACKET_HEADER_SIZE + SWMP_MAX_PEERS * SWMP_HORSE_TABLE_MAX_SIZE];
    size_t size = SWMP_PACKET_HEADER_SIZE;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const SwmpPeerHorses *t = &l->horses[peer];
        if (peer == s->local_peer) {
            if (table && table->peer == peer) size += swmp_horse_table_encode(data + size, sizeof data - size, table);
        } else if (host && t->received_at && now - t->received_at < SWMP_POSITION_TIMEOUT_MS &&
                   swmp_session_peer(s, peer)) {
            size += swmp_horse_table_encode(data + size, sizeof data - size, &t->table);
        }
    }
    if (size == SWMP_PACKET_HEADER_SIZE) return;
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_HORSES,
        .payload_size = (uint32_t)(size - SWMP_PACKET_HEADER_SIZE), .session_id = s->session_id,
        .sender_peer = s->local_peer, .channel = SWMP_CHANNEL_STATE, .tick = host ? l->roster_epoch : 0,
    };
    swmp_session_next_sequence(s, SWMP_CHANNEL_STATE, &h.sequence);
    if (swmp_packet_encode(data, size, &h) != SWMP_PACKET_OK) return;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        const SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer != SWMP_UNASSIGNED_PEER &&
            (host || link->peer == SWMP_HOST_PEER))
            l->transport.send(l->transport.context, link->connection, SWMP_CHANNEL_STATE, data, size);
    }
}

static void horses_packet(SwmpLobby *l, const SwmpPacketHeader *h, const uint8_t *data, uint64_t now) {
    bool host = l->session.role == SWMP_ROLE_HOST;
    if (host ? h->sender_peer == SWMP_HOST_PEER || h->tick :
        h->sender_peer != SWMP_HOST_PEER || h->tick != l->roster_epoch) return;
    SwmpHorseTable tables[SWMP_MAX_PEERS];
    unsigned count = 0;
    for (size_t size = h->payload_size, used; size; data += used, size -= used) {
        used = count < SWMP_MAX_PEERS ? swmp_horse_table_decode(&tables[count], data, size) : 0;
        if (!used || (host && tables[count].peer != h->sender_peer) || !swmp_session_peer(&l->session, tables[count].peer))
            return;
        for (unsigned i = 0; i < count; i++)
            if (tables[i].peer == tables[count].peer) return;
        count++;
    }
    if (swmp_session_receive(&l->session, h) != SWMP_RECEIVE_ACCEPT) return;
    for (unsigned i = 0; i < count; i++) {
        SwmpPeerHorses *to = &l->horses[tables[i].peer];
        // The host repeats a client's table until the next one arrives.
        if (tables[i].peer == l->session.local_peer ||
            (to->received_at && to->table.sampled_ms == tables[i].sampled_ms)) continue;
        *to = (SwmpPeerHorses){.table = tables[i], .received_at = now};
    }
}

void swmp_lobby_send_enemy_poses(SwmpLobby *l, const SwmpEnemyPoseTable *table, uint64_t now) {
    SwmpSession *s = &l->session;
    bool host = s->role == SWMP_ROLE_HOST;
    if ((!host && s->role != SWMP_ROLE_CLIENT) || !s->session_id || l->joining || now < l->next_enemy_poses_at ||
        swmp_session_peer_count(s) < 2) return;
    l->next_enemy_poses_at = now + SWMP_POSITION_INTERVAL_MS;
    static uint8_t data[SWMP_PACKET_HEADER_SIZE + SWMP_MAX_PEERS * SWMP_ENEMY_POSE_TABLE_MAX_SIZE];  // the lobby thread's
    size_t size = SWMP_PACKET_HEADER_SIZE;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const SwmpPeerEnemyPoses *t = &l->enemy_poses[peer];
        if (peer == s->local_peer) {
            if (table && table->peer == peer && table->count)
                size += swmp_enemy_pose_table_encode(data + size, sizeof data - size, table);
        } else if (host && t->received_at && now - t->received_at < SWMP_POSITION_TIMEOUT_MS && t->table.count &&
                   swmp_session_peer(s, peer)) {
            size += swmp_enemy_pose_table_encode(data + size, sizeof data - size, &t->table);
        }
    }
    if (size == SWMP_PACKET_HEADER_SIZE) return;
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_ENEMY_POSES,
        .payload_size = (uint32_t)(size - SWMP_PACKET_HEADER_SIZE), .session_id = s->session_id,
        .sender_peer = s->local_peer, .channel = SWMP_CHANNEL_STATE, .tick = host ? l->roster_epoch : 0,
    };
    swmp_session_next_sequence(s, SWMP_CHANNEL_STATE, &h.sequence);
    if (swmp_packet_encode(data, size, &h) != SWMP_PACKET_OK) return;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        const SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer != SWMP_UNASSIGNED_PEER &&
            (host || link->peer == SWMP_HOST_PEER))
            l->transport.send(l->transport.context, link->connection, SWMP_CHANNEL_STATE, data, size);
    }
}

static void enemy_poses_packet(SwmpLobby *l, const SwmpPacketHeader *h, const uint8_t *data, uint64_t now) {
    bool host = l->session.role == SWMP_ROLE_HOST;
    if (host ? h->sender_peer == SWMP_HOST_PEER || h->tick :
        h->sender_peer != SWMP_HOST_PEER || h->tick != l->roster_epoch) return;
    static SwmpEnemyPoseTable tables[SWMP_MAX_PEERS];  // the lobby thread's
    unsigned count = 0;
    for (size_t size = h->payload_size, used; size; data += used, size -= used) {
        used = count < SWMP_MAX_PEERS ? swmp_enemy_pose_table_decode(&tables[count], data, size) : 0;
        if (!used || (host && tables[count].peer != h->sender_peer) || !swmp_session_peer(&l->session, tables[count].peer))
            return;
        for (unsigned i = 0; i < count; i++)
            if (tables[i].peer == tables[count].peer) return;
        count++;
    }
    if (swmp_session_receive(&l->session, h) != SWMP_RECEIVE_ACCEPT) return;
    for (unsigned i = 0; i < count; i++) {
        SwmpPeerEnemyPoses *to = &l->enemy_poses[tables[i].peer];
        if (tables[i].peer == l->session.local_peer ||
            (to->received_at && to->table.sampled_ms == tables[i].sampled_ms)) continue;
        *to = (SwmpPeerEnemyPoses){.table = tables[i], .received_at = now};
    }
}

bool swmp_lobby_send_horse_hit(SwmpLobby *l, const SwmpHorseHit *hit) {
    SwmpSession *s = &l->session;
    SwmpControl msg = {.horse_hit = *hit};
    msg.horse_hit.attacker = s->local_peer;
    uint8_t to = s->role == SWMP_ROLE_HOST ? hit->target : SWMP_HOST_PEER;
    if (!swmp_session_peer(s, hit->target) || hit->target == s->local_peer) return false;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer == to)
            return send_control(l, link, SWMP_MSG_HORSE_HIT, &msg);
    }
    return false;
}

bool swmp_lobby_send_player_hit(SwmpLobby *l, const SwmpPlayerHit *hit) {
    SwmpSession *s = &l->session;
    SwmpControl msg = {.player_hit = *hit};
    msg.player_hit.attacker = s->local_peer;
    if (!l->pvp || !swmp_session_peer(s, hit->target)) return false;
    if (s->role == SWMP_ROLE_HOST) {
        broadcast(l, SWMP_MSG_PLAYER_HIT, &msg, SWMP_UNASSIGNED_PEER);
        return true;
    }
    if (s->role != SWMP_ROLE_CLIENT) return false;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer == SWMP_HOST_PEER)
            return send_control(l, link, SWMP_MSG_PLAYER_HIT, &msg);
    }
    return false;
}

bool swmp_lobby_send_enemy_hit(SwmpLobby *l, const SwmpEnemyHit *hit) {
    SwmpSession *s = &l->session;
    SwmpControl msg = {.enemy_hit = *hit};
    msg.enemy_hit.attacker = s->local_peer;
    if (s->role == SWMP_ROLE_HOST) {
        broadcast(l, SWMP_MSG_DAMAGE_APPLIED, &msg, SWMP_UNASSIGNED_PEER);
        return true;
    }
    if (s->role != SWMP_ROLE_CLIENT) return false;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (link->connection && !link->closing && link->peer == SWMP_HOST_PEER)
            return send_control(l, link, SWMP_MSG_DAMAGE_REQUEST, &msg);
    }
    return false;
}

static void position_packet(SwmpLobby *l, const SwmpPacketHeader *h, const uint8_t *data, uint64_t now) {
    bool host = l->session.role == SWMP_ROLE_HOST;
    size_t size = h->payload_size;
    SwmpHostEnvironment environment = {0};
    if (!size || (data[0] & ~(STATE_ENVIRONMENT | STATE_PVP | STATE_LEVEL)) || (host && data[0])) return;
    bool has_environment = (data[0] & STATE_ENVIRONMENT) != 0, pvp = (data[0] & STATE_PVP) != 0;
    bool has_level = (data[0] & STATE_LEVEL) != 0;
    float level[3] = {0};
    data++;
    size--;
    if (has_environment) {
        if (size < SWMP_ENVIRONMENT_SIZE || !swmp_environment_decode(&environment.state, data)) return;
        data += SWMP_ENVIRONMENT_SIZE;
        size -= SWMP_ENVIRONMENT_SIZE;
    }
    if (has_level) {
        if (size < SWMP_LEVEL_SIZE) return;
        for (unsigned i = 0; i < 3; i++) {
            uint32_t bits = 0;
            for (unsigned b = 0; b < 4; b++) bits |= (uint32_t)data[i * 4 + b] << (8 * b);
            memcpy(&level[i], &bits, sizeof bits);
        }
        if (!level_points_valid(level)) return;
        data += SWMP_LEVEL_SIZE;
        size -= SWMP_LEVEL_SIZE;
    }
    if ((host ? size > SWMP_PLAYER_SNAPSHOT_MAX_SIZE || h->tick : h->tick != l->roster_epoch) ||
        swmp_session_accept(&l->session, h) != SWMP_RECEIVE_ACCEPT) return;
    SwmpPosition positions[SWMP_MAX_PEERS] = {0};
    while (size) {
        SwmpPlayerSnapshot p;
        size_t used = swmp_player_snapshot_decode(&p, data, size);
        if (!used || (host && used != size) || !p.area_id ||
            (host && p.peer_id != h->sender_peer) || !swmp_session_peer(&l->session, p.peer_id) ||
            positions[p.peer_id].snapshot.area_id) return;
        positions[p.peer_id] = (SwmpPosition){.snapshot = p, .received_at = now};
        data += used;
        size -= used;
    }
    if (has_environment) {
        environment.area_id = positions[SWMP_HOST_PEER].snapshot.area_id;
        if (!environment.area_id) return;
        environment.received_at = now;
    }
    swmp_session_receive(&l->session, h);
    if (host) {
        l->positions[h->sender_peer] = positions[h->sender_peer];
    } else {
        l->environment = environment;
        l->pvp = pvp;
        l->level_valid = has_level;
        memcpy(l->level, level, sizeof l->level);
        for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++)
            if (i != l->session.local_peer) l->positions[i] = positions[i];
    }
}

static void packet(SwmpLobby *l, const SwmpTransportEvent *event, SwmpLobbyLink *link, uint64_t now) {
    SwmpPacketHeader h;
    SwmpControl m;
    if (!link || link->closing || swmp_packet_decode(&h, event->data, event->size) != SWMP_PACKET_OK ||
        h.channel != event->channel || h.flags != 0) return;
    const uint8_t *data = event->data + SWMP_PACKET_HEADER_SIZE;
    if (h.type == SWMP_MSG_PLAYER_SNAPSHOT) {
        if (!l->joining && h.sender_peer == link->peer) position_packet(l, &h, data, now);
        return;
    }
    if (h.type == SWMP_MSG_ACTOR_HEALTH) {
        if (!l->joining && h.sender_peer == link->peer) enemies_packet(l, &h, data, now);
        return;
    }
    if (h.type == SWMP_MSG_HORSES) {
        if (!l->joining && h.sender_peer == link->peer) horses_packet(l, &h, data, now);
        return;
    }
    if (h.type == SWMP_MSG_ENEMY_POSES) {
        if (!l->joining && h.sender_peer == link->peer) enemy_poses_packet(l, &h, data, now);
        return;
    }
    if (h.channel != SWMP_CHANNEL_CONTROL ||
        !swmp_control_decode(&m, (SwmpMessageType)h.type, data, h.payload_size)) return;
    if (l->joining) {
        if (h.sender_peer != SWMP_HOST_PEER || !h.session_id) return;
        if (h.type == SWMP_MSG_WELCOME) welcome(l, link, &h, &m);
        else if (h.type == SWMP_MSG_REJECT) fail(l, m.reject.code, m.reject.text);
        return;
    }
    bool host = l->session.role == SWMP_ROLE_HOST;
    if (host && link->peer == SWMP_UNASSIGNED_PEER) {
        if (h.type == SWMP_MSG_HELLO && h.sender_peer == SWMP_UNASSIGNED_PEER && !h.session_id && !h.sequence)
            hello(l, link, &m, now);
        return;
    }
    if (h.sender_peer != link->peer) return;
    if (host && h.type != SWMP_MSG_PING && h.type != SWMP_MSG_PONG &&
        h.type != SWMP_MSG_EQUIPMENT && h.type != SWMP_MSG_ITEM_PICKUP && h.type != SWMP_MSG_DAMAGE_REQUEST &&
        h.type != SWMP_MSG_PLAYER_HIT && h.type != SWMP_MSG_HORSE_HIT) return;
    SwmpSession *s = &l->session;
    if (swmp_session_accept(s, &h) != SWMP_RECEIVE_ACCEPT) return;
    switch (h.type) {
    case SWMP_MSG_ITEM_PICKUP:
        if (host) route_pickup(l, m.pickup, h.sender_peer, now);
        else if (s->local_peer == (m.pickup.result == SWMP_PICKUP_REQUEST ? m.pickup.owner : m.pickup.collector) &&
                 l->pickup_received) l->pickup_received(&m.pickup);
        break;
    case SWMP_MSG_DAMAGE_REQUEST:
        // Only the attacker can report its own hit. The host applies it and tells the other clients.
        if (!host || m.enemy_hit.attacker != h.sender_peer) return;
        if (l->enemy_hit_received) l->enemy_hit_received(&m.enemy_hit);
        broadcast(l, SWMP_MSG_DAMAGE_APPLIED, &m, h.sender_peer);
        break;
    case SWMP_MSG_DAMAGE_APPLIED:
        if (host || h.sender_peer != SWMP_HOST_PEER || m.enemy_hit.attacker == s->local_peer ||
            !swmp_session_peer(s, m.enemy_hit.attacker)) return;
        if (l->enemy_hit_received) l->enemy_hit_received(&m.enemy_hit);
        break;
    case SWMP_MSG_PLAYER_HIT: {
        // Only the attacker reports its own hit, on a player in the session, and only while the host allows PvP.
        // The host applies a hit on itself and tells every client but the attacker; the target applies it, the
        // others show its element.
        const SwmpPlayerHit *hit = &m.player_hit;
        if (host) {
            if (!l->pvp || hit->attacker != h.sender_peer || !swmp_session_peer(s, hit->target)) return;
            if (l->player_hit_received) l->player_hit_received(hit);
            broadcast(l, SWMP_MSG_PLAYER_HIT, &m, h.sender_peer);
        } else {
            if (h.sender_peer != SWMP_HOST_PEER || !l->pvp || hit->attacker == s->local_peer ||
                !swmp_session_peer(s, hit->attacker) || !swmp_session_peer(s, hit->target)) return;
            if (l->player_hit_received) l->player_hit_received(hit);
        }
        break;
    }
    case SWMP_MSG_HORSE_HIT: {
        const SwmpHorseHit *hit = &m.horse_hit;
        if (!swmp_session_peer(s, hit->attacker) || hit->attacker == s->local_peer ||
            (host ? hit->attacker != h.sender_peer : h.sender_peer != SWMP_HOST_PEER)) return;
        if (hit->target == s->local_peer) {
            if (l->horse_hit_received) l->horse_hit_received(hit);
            break;
        }
        for (size_t i = 0; host && i < SWMP_LOBBY_LINKS; i++) {
            SwmpLobbyLink *to = &l->links[i];
            if (to->connection && !to->closing && to->peer == hit->target) send_control(l, to, SWMP_MSG_HORSE_HIT, &m);
        }
        break;
    }
    case SWMP_MSG_EQUIPMENT: {
        uint8_t peer = m.equipment.peer;
        if ((host && peer != h.sender_peer) || peer == s->local_peer || !swmp_session_peer(s, peer)) return;
        SwmpEquipment *state = &l->equipment[peer];
        uint32_t revision = m.equipment.state.revision;
        if (state->revision && (int32_t)(revision - state->revision) <= 0) return;
        *state = m.equipment.state;
        if (host) broadcast(l, SWMP_MSG_EQUIPMENT, &m, peer);
        break;
    }
    case SWMP_MSG_PEER_JOINED:
        if (!swmp_session_add_remote_peer(s, m.peer.id, m.peer.name)) return;
        l->roster_epoch = h.tick;
        if (l->peer_changed) l->peer_changed(s->peers[m.peer.id].name, true, now);
        break;
    case SWMP_MSG_PEER_LEFT:
        if (!remove_peer(l, m.peer.id, now)) return;
        l->roster_epoch = h.tick;
        break;
    case SWMP_MSG_START:
        if (!swmp_session_remote_start(s)) return;
        break;
    case SWMP_MSG_PING:
        if (!send_control(l, link, SWMP_MSG_PONG, &m)) close_link(l, link);
        break;
    case SWMP_MSG_PONG:
        break;
    default:
        return;
    }
    swmp_session_receive(s, &h);
}

void swmp_lobby_poll(SwmpLobby *l, uint64_t now) {
    uint64_t connect_timeout = l->transport.connect_timeout_ms;
    uint64_t join_timeout = l->waiting_welcome || !connect_timeout ? SWMP_LOBBY_TIMEOUT_MS : connect_timeout;
    if (l->joining && now - l->join_started_at >= join_timeout) {
        fail(l, SWMP_REJECT_NONE, l->waiting_welcome || !connect_timeout ?
             "Lobby handshake timed out" : "Lobby connection timed out");
        return;
    }
    if (!l->joining && l->session.state == SWMP_SESSION_OFFLINE) return;
    for (size_t i = 0; i < SWMP_LOBBY_LINKS; i++) {
        SwmpLobbyLink *link = &l->links[i];
        if (link->connection && link->peer == SWMP_UNASSIGNED_PEER &&
            now - link->connected_at >= SWMP_LOBBY_TIMEOUT_MS)
            close_link(l, link);
    }
    SwmpTransportEvent event;
    // A busy backend must not monopolize the caller's update.
    for (unsigned i = 0; i < 64 && l->transport.poll(l->transport.context, &event); i++) {
        SwmpLobbyLink *link = find_link(l, event.connection);
        switch (event.type) {
        case SWMP_TRANSPORT_INVITE_READY:
            if (event.text && l->session.role == SWMP_ROLE_HOST)
                snprintf(l->invite, sizeof l->invite, "%s", event.text);
            break;
        case SWMP_TRANSPORT_PEER_CONNECTED:
            connected(l, &event, now);
            break;
        case SWMP_TRANSPORT_PEER_DISCONNECTED:
            disconnected(l, link, now);
            break;
        case SWMP_TRANSPORT_PACKET:
            packet(l, &event, link, now);
            break;
        case SWMP_TRANSPORT_ERROR:
            fail(l, SWMP_REJECT_NONE, event.text ? event.text : "Lobby transport failed");
            break;
        }
        if (!l->joining && l->session.state == SWMP_SESSION_OFFLINE) return;
    }
}

bool swmp_lobby_start(SwmpLobby *l) {
    if (!swmp_session_start(&l->session)) return false;
    broadcast(l, SWMP_MSG_START, NULL, SWMP_UNASSIGNED_PEER);
    return true;
}
