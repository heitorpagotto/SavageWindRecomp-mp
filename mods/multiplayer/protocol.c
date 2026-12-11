#include "lobby_protocol.h"

#include <math.h>
#include <string.h>

static const uint32_t SWMP_MAGIC = 0x53574d50u;  // SWMP

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)(v >> 32));
    put32(p + 4, (uint32_t)v);
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] << 8 | p[1]); }

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) << 32 | get32(p + 4); }

static bool type_valid(uint8_t type) {
    switch (type) {
    case SWMP_MSG_HELLO:
    case SWMP_MSG_WELCOME:
    case SWMP_MSG_REJECT:
    case SWMP_MSG_PEER_JOINED:
    case SWMP_MSG_PEER_LEFT:
    case SWMP_MSG_START:
    case SWMP_MSG_PING:
    case SWMP_MSG_PONG:
    case SWMP_MSG_PLAYER_SNAPSHOT:
    case SWMP_MSG_EQUIPMENT:
    case SWMP_MSG_ITEM_PICKUP:
    case SWMP_MSG_DAMAGE_REQUEST:
    case SWMP_MSG_DAMAGE_APPLIED:
    case SWMP_MSG_ACTOR_HEALTH:
    case SWMP_MSG_PLAYER_HIT:
    case SWMP_MSG_HORSES:
    case SWMP_MSG_HORSE_HIT:
    case SWMP_MSG_ENEMY_POSES:
    case SWMP_MSG_FLAG_TRANSACTION:
    case SWMP_MSG_CHEST_REWARD:
    case SWMP_MSG_WORLD_PHASE:
    case SWMP_MSG_RESYNC_REQUEST:
    case SWMP_MSG_RESYNC_SNAPSHOT:
        return true;
    default:
        return false;
    }
}

static bool type_channel_valid(uint8_t type, uint8_t channel) {
    if ((type >= SWMP_MSG_HELLO && type <= SWMP_MSG_PONG) ||
        type == SWMP_MSG_EQUIPMENT || type == SWMP_MSG_ITEM_PICKUP ||
        type == SWMP_MSG_DAMAGE_REQUEST || type == SWMP_MSG_DAMAGE_APPLIED || type == SWMP_MSG_PLAYER_HIT ||
        type == SWMP_MSG_HORSE_HIT)
        return channel == SWMP_CHANNEL_CONTROL;
    if (type == SWMP_MSG_PLAYER_SNAPSHOT || type == SWMP_MSG_ACTOR_HEALTH || type == SWMP_MSG_HORSES ||
        type == SWMP_MSG_ENEMY_POSES)
        return channel == SWMP_CHANNEL_STATE;
    return channel == SWMP_CHANNEL_EVENT;
}

static SwmpPacketError validate(const SwmpPacketHeader *h) {
    if (!h) return SWMP_PACKET_BUFFER_TOO_SMALL;
    if (h->version != SWMP_PROTOCOL_VERSION) return SWMP_PACKET_BAD_VERSION;
    if (!type_valid(h->type)) return SWMP_PACKET_BAD_TYPE;
    if ((h->flags & ~SWMP_FLAG_KNOWN) ||
        (h->flags & (SWMP_FLAG_REQUEST | SWMP_FLAG_RESPONSE)) ==
            (SWMP_FLAG_REQUEST | SWMP_FLAG_RESPONSE))
        return SWMP_PACKET_BAD_FLAGS;
    if (h->channel >= SWMP_CHANNEL_COUNT) return SWMP_PACKET_BAD_CHANNEL;
    if (!type_channel_valid(h->type, h->channel)) return SWMP_PACKET_BAD_CHANNEL;
    if (h->sender_peer >= SWMP_MAX_PEERS &&
        !(h->sender_peer == SWMP_UNASSIGNED_PEER && h->type == SWMP_MSG_HELLO))
        return SWMP_PACKET_BAD_PEER;
    if (h->payload_size > SWMP_MAX_PAYLOAD_SIZE) return SWMP_PACKET_BAD_PAYLOAD_SIZE;
    return SWMP_PACKET_OK;
}

SwmpPacketError swmp_packet_encode(uint8_t *out, size_t out_size, const SwmpPacketHeader *h) {
    SwmpPacketError error = validate(h);
    if (error != SWMP_PACKET_OK) return error;
    size_t packet_size = SWMP_PACKET_HEADER_SIZE + (size_t)h->payload_size;
    if (!out || out_size < packet_size) return SWMP_PACKET_BUFFER_TOO_SMALL;
    put32(out, SWMP_MAGIC);
    put16(out + 4, h->version);
    out[6] = h->type;
    out[7] = h->flags;
    put32(out + 8, h->payload_size);
    put64(out + 12, h->session_id);
    out[20] = h->sender_peer;
    out[21] = h->channel;
    put16(out + 22, 0);
    put32(out + 24, h->sequence);
    put32(out + 28, h->tick);
    return SWMP_PACKET_OK;
}

SwmpPacketError swmp_packet_decode(SwmpPacketHeader *h, const uint8_t *packet, size_t packet_size) {
    if (!h || !packet || packet_size < SWMP_PACKET_HEADER_SIZE) return SWMP_PACKET_BUFFER_TOO_SMALL;
    if (get32(packet) != SWMP_MAGIC) return SWMP_PACKET_BAD_MAGIC;
    if (get16(packet + 22) != 0) return SWMP_PACKET_BAD_RESERVED;
    SwmpPacketHeader decoded = {
        .version = get16(packet + 4),
        .type = packet[6],
        .flags = packet[7],
        .payload_size = get32(packet + 8),
        .session_id = get64(packet + 12),
        .sender_peer = packet[20],
        .channel = packet[21],
        .sequence = get32(packet + 24),
        .tick = get32(packet + 28),
    };
    SwmpPacketError error = validate(&decoded);
    if (error != SWMP_PACKET_OK) return error;
    if (packet_size != SWMP_PACKET_HEADER_SIZE + (size_t)decoded.payload_size)
        return SWMP_PACKET_SIZE_MISMATCH;
    *h = decoded;
    return SWMP_PACKET_OK;
}

const char *swmp_packet_error_string(SwmpPacketError error) {
    switch (error) {
    case SWMP_PACKET_OK: return "ok";
    case SWMP_PACKET_BUFFER_TOO_SMALL: return "buffer too small";
    case SWMP_PACKET_BAD_MAGIC: return "bad magic";
    case SWMP_PACKET_BAD_VERSION: return "unsupported protocol version";
    case SWMP_PACKET_BAD_TYPE: return "unknown message type";
    case SWMP_PACKET_BAD_FLAGS: return "unknown packet flags";
    case SWMP_PACKET_BAD_CHANNEL: return "unknown channel";
    case SWMP_PACKET_BAD_PEER: return "invalid peer";
    case SWMP_PACKET_BAD_RESERVED: return "reserved header bits are set";
    case SWMP_PACKET_BAD_PAYLOAD_SIZE: return "payload too large";
    case SWMP_PACKET_SIZE_MISMATCH: return "packet size mismatch";
    }
    return "unknown packet error";
}

bool swmp_gear_set_valid(SwmpGearSet gear) {
    for (unsigned i = 0; i < SWMP_ARMOR_SLOTS; i++)
        if (gear.armor_dye[i] > SWMP_ARMOR_DYE_MAX || (!gear.armor[i] && gear.armor_dye[i])) return false;
    SwmpGearFamily weapon = swmp_gear_family(gear.id[SWMP_GEAR_WEAPON]);
    return (!gear.id[SWMP_GEAR_WEAPON] ||
            (weapon >= SWMP_GEAR_FAMILY_SWORD && weapon <= SWMP_GEAR_FAMILY_SPEAR)) &&
           (!gear.id[SWMP_GEAR_SHIELD] || swmp_gear_family(gear.id[SWMP_GEAR_SHIELD]) == SWMP_GEAR_FAMILY_SHIELD) &&
           (!gear.id[SWMP_GEAR_BOW] || swmp_gear_family(gear.id[SWMP_GEAR_BOW]) == SWMP_GEAR_FAMILY_BOW);
}

enum {
    GEAR_POSE_SIZE = 12,
    GEAR_POSES_AT = 44,
    NOCKED_ARROW_AT = GEAR_POSES_AT + GEAR_POSE_SIZE * SWMP_GEAR_SLOTS,
    BOW_ANIMATION_AT = NOCKED_ARROW_AT + 1,
    ANIMATION_ACTIVATION_AT = NOCKED_ARROW_AT + 2,
    ANIMATION_PHASE_AT = NOCKED_ARROW_AT + 3,
    ARROW_POSE_AT = NOCKED_ARROW_AT + 4,
    SAMPLED_MS_AT = ARROW_POSE_AT + GEAR_POSE_SIZE,
    SHIELD_ANIMATION_AT = SAMPLED_MS_AT + 4,
    HELD_MATERIALS_AT = SHIELD_ANIMATION_AT + 1,
    ITEM_POSES_AT = HELD_MATERIALS_AT + 1,
    ITEM_POSE_SIZE = 19,
    WARP_AMOUNT_AT = ITEM_POSES_AT + ITEM_POSE_SIZE * SWMP_ITEM_SLOTS,
    HORSE_GAIT_AT = WARP_AMOUNT_AT + 1,
    HORSE_PHASE_AT = HORSE_GAIT_AT + 1,
    HORSE_POSE_AT = HORSE_PHASE_AT + 1,
    RUNE_AT = HORSE_POSE_AT + GEAR_POSE_SIZE,
    // bit 0: lit torch, bit 1: weapon on the hand bone, bit 2: swing trail, bits 3 to 7: trail length
    WEAPON_STATE_AT = RUNE_AT + 1,
    RUNE_POSE_AT = WEAPON_STATE_AT + 1,
    RAGDOLL_AT = RUNE_POSE_AT + GEAR_POSE_SIZE,
};

_Static_assert(RAGDOLL_AT + 1 == SWMP_PLAYER_SNAPSHOT_SIZE, "snapshot size must include the ragdoll flag");

static bool pose_offset_valid(const SwmpGearPose *pose) {
    for (unsigned i = 0; i < 3; i++) {
        int offset = pose->offset_mm[i];
        if (offset < -SWMP_GEAR_OFFSET_LIMIT_MM || offset > SWMP_GEAR_OFFSET_LIMIT_MM) return false;
    }
    return true;
}

static bool gear_pose_valid(const SwmpPlayerSnapshot *s) {
    for (unsigned slot = 0; slot < SWMP_GEAR_SLOTS; slot++) {
        if (!(s->flags & swmp_gear_pose_flag(slot))) continue;
        if (!s->equipment_revision || !pose_offset_valid(&s->gear_pose[slot])) return false;
    }
    if (s->bow_animation >= SWMP_BOW_ANIM_COUNT ||
        (s->bow_animation && !(s->flags & SWMP_PLAYER_BOW_POSE))) return false;
    if (s->shield_animation >= SWMP_SHIELD_ANIM_COUNT ||
        (s->shield_animation && !(s->flags & SWMP_PLAYER_SHIELD_POSE))) return false;
    if (s->horse_gait >= SWMP_HORSE_GAIT_COUNT ||
        (s->horse_gait ? !s->area_id || !pose_offset_valid(&s->horse_pose) : s->horse_phase != 0)) return false;
    if (s->rune >= SWMP_RUNE_COUNT || (s->rune && (!s->area_id || !pose_offset_valid(&s->rune_pose))) ||
        ((s->torch_lit || s->weapon_in_hand || s->weapon_blur) && !(s->flags & SWMP_PLAYER_WEAPON_POSE)) ||
        s->blur_length > SWMP_BLUR_LENGTH_MAX) return false;
    return s->nocked_arrow == SWMP_ARROW_NONE ||
           (s->nocked_arrow < SWMP_ARROW_COUNT && (s->flags & SWMP_PLAYER_BOW_POSE) &&
            pose_offset_valid(&s->arrow_pose));
}

static void put_gear_pose(uint8_t *data, const SwmpGearPose *pose) {
    for (unsigned i = 0; i < 3; i++) put16(data + 2 * i, (uint16_t)pose->offset_mm[i]);
    for (unsigned i = 0; i < 3; i++) put16(data + 6 + 2 * i, (uint16_t)pose->rotation[i]);
}

static void get_gear_pose(SwmpGearPose *pose, const uint8_t *data) {
    for (unsigned i = 0; i < 3; i++) pose->offset_mm[i] = (int16_t)get16(data + 2 * i);
    for (unsigned i = 0; i < 3; i++) pose->rotation[i] = (int16_t)get16(data + 6 + 2 * i);
}

static bool ragdoll_component_valid(unsigned i, int16_t value) {
    int limit = i < 9 ? SWMP_RAGDOLL_BASIS_LIMIT : SWMP_RAGDOLL_OFFSET_LIMIT_MM;
    return value >= -limit && value <= limit;
}

// The largest component is left out, and its sign is made positive. The others fit in 10 bits each.
uint32_t swmp_pack_rotation(const float q[4]) {
    unsigned largest = 0;
    for (unsigned i = 1; i < 4; i++)
        if (fabsf(q[i]) > fabsf(q[largest])) largest = i;
    uint32_t packed = largest;
    for (unsigned i = 0; i < 4; i++) {
        if (i == largest) continue;
        float value = (q[largest] < 0 ? -q[i] : q[i]) * 1.41421356f;
        long unit = lroundf(fmaxf(-1, fminf(1, value)) * 511) + 512;
        packed = packed << 10 | (uint32_t)unit;
    }
    return packed;
}

void swmp_unpack_rotation(uint32_t packed, float q[4]) {
    unsigned largest = packed >> 30;
    float rest = 1;
    for (unsigned i = 4; i-- > 0;) {
        if (i == largest) continue;
        q[i] = ((int)(packed & 1023) - 512) / (511 * 1.41421356f);
        rest -= q[i] * q[i];
        packed >>= 10;
    }
    q[largest] = sqrtf(fmaxf(0, rest));
}

static size_t rider_size(const uint8_t mask[SWMP_RIDER_MASK_SIZE]) {
    size_t size = SWMP_RIDER_MASK_SIZE + SWMP_POSE_ROOTS * 6u;
    for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++) size += (mask[bone / 8] >> (bone % 8)) & 1 ? 4u : 0;
    return size;
}

static bool rider_mask_valid(const uint8_t mask[SWMP_RIDER_MASK_SIZE]) {
    return (mask[0] & 3) == 3 && !(mask[SWMP_RIDER_MASK_SIZE - 1] >> (SWMP_RAGDOLL_BONES % 8));
}

static size_t pose_size(uint8_t kind, const uint8_t *mask) {
    return kind == SWMP_POSE_RAGDOLL ? 24u * SWMP_RAGDOLL_BONES : kind == SWMP_POSE_RIDER ? rider_size(mask) : 0;
}

size_t swmp_player_snapshot_encode(uint8_t *out, size_t capacity, const SwmpPlayerSnapshot *s) {
    if (!out || !s || s->peer_id >= SWMP_MAX_PEERS || (s->flags & ~SWMP_PLAYER_STATE_KNOWN)) return 0;
    if (s->ragdoll >= SWMP_POSE_COUNT || (s->ragdoll == SWMP_POSE_RIDER && !rider_mask_valid(s->rider.mask))) return 0;
    size_t size = SWMP_PLAYER_SNAPSHOT_SIZE + pose_size(s->ragdoll, s->rider.mask);
    if (capacity < size || (s->ragdoll && !s->area_id) || (s->animation_phase && !s->animation_activation)) return 0;
    if (!gear_pose_valid(s) || s->held_materials > SWMP_HELD_MATERIAL_LIMIT) return 0;
    out[0] = s->peer_id;
    out[1] = s->flags;
    put16(out + 2, s->action);
    put32(out + 4, s->area_id);
    put32(out + 8, s->phase_id);
    for (int i = 0; i < 3; i++) put32(out + 12 + i * 4, (uint32_t)s->position_mm[i]);
    for (int i = 0; i < 3; i++) put16(out + 24 + i * 2, (uint16_t)s->rotation[i]);
    for (int i = 0; i < 3; i++) put16(out + 30 + i * 2, (uint16_t)s->velocity_cm_s[i]);
    put16(out + 36, s->health_q4);
    put16(out + 38, s->stamina_q4);
    put32(out + 40, s->equipment_revision);
    memset(out + GEAR_POSES_AT, 0, SWMP_PLAYER_SNAPSHOT_SIZE - GEAR_POSES_AT);
    for (unsigned slot = 0; slot < SWMP_GEAR_SLOTS; slot++)
        if (s->flags & swmp_gear_pose_flag(slot))
            put_gear_pose(out + GEAR_POSES_AT + GEAR_POSE_SIZE * slot, &s->gear_pose[slot]);
    out[NOCKED_ARROW_AT] = s->nocked_arrow;
    out[BOW_ANIMATION_AT] = s->bow_animation;
    out[ANIMATION_ACTIVATION_AT] = s->animation_activation;
    out[ANIMATION_PHASE_AT] = s->animation_phase;
    if (s->nocked_arrow) put_gear_pose(out + ARROW_POSE_AT, &s->arrow_pose);
    put32(out + SAMPLED_MS_AT, s->sampled_ms);
    out[SHIELD_ANIMATION_AT] = s->shield_animation;
    out[HELD_MATERIALS_AT] = s->held_materials;
    out[WARP_AMOUNT_AT] = s->warp_amount;
    out[HORSE_GAIT_AT] = s->horse_gait;
    out[HORSE_PHASE_AT] = s->horse_phase;
    if (s->horse_gait) put_gear_pose(out + HORSE_POSE_AT, &s->horse_pose);
    out[RUNE_AT] = s->rune;
    out[WEAPON_STATE_AT] = (uint8_t)(s->torch_lit | s->weapon_in_hand << 1 | s->weapon_blur << 2 |
                                     (s->weapon_blur ? s->blur_length : 0) << 3);
    if (s->rune) put_gear_pose(out + RUNE_POSE_AT, &s->rune_pose);
    out[RAGDOLL_AT] = s->ragdoll;
    if (s->ragdoll == SWMP_POSE_RIDER) {
        uint8_t *p = out + SWMP_PLAYER_SNAPSHOT_SIZE;
        memcpy(p, s->rider.mask, SWMP_RIDER_MASK_SIZE);
        p += SWMP_RIDER_MASK_SIZE;
        for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++, p += 2) put16(p, (uint16_t)s->rider.root_mm[i / 3][i % 3]);
        for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++) {
            if (!swmp_rider_bone(&s->rider, bone)) continue;
            put32(p, s->rider.rotation[bone]);
            p += 4;
        }
    }
    if (s->ragdoll == SWMP_POSE_RAGDOLL) {
        uint8_t *p = out + SWMP_PLAYER_SNAPSHOT_SIZE;
        for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++)
            for (unsigned i = 0; i < 12; i++, p += 2) {
                int16_t value = s->bones[bone].matrix[i];
                if (!ragdoll_component_valid(i, value)) return 0;
                put16(p, (uint16_t)value);
            }
    }
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        const SwmpItemPose *item = &s->items[i];
        if (!!item->model != !!item->instance || (item->model && !s->area_id) ||
            (item->released && !item->model) || (item->collectible && !item->released) ||
            (item->exploded && (!item->released || item->collectible)) ||
            item->carried_for > SWMP_MAX_PEERS || (item->carried_for && item->collectible))
            return 0;
        if (!item->model) continue;
        uint8_t *p = out + ITEM_POSES_AT + i * ITEM_POSE_SIZE;
        put32(p, item->model);
        put16(p + 4, item->instance);
        p[18] = (uint8_t)(item->collectible | item->released << 1 | item->exploded << 2 | item->carried_for << 3);
        for (unsigned axis = 0; axis < 3; axis++) {
            put16(p + 6 + 2 * axis, (uint16_t)item->offset_cm[axis]);
            put16(p + 12 + 2 * axis, (uint16_t)item->rotation[axis]);
        }
    }
    return size;
}

size_t swmp_player_snapshot_decode(SwmpPlayerSnapshot *s, const uint8_t *data, size_t size) {
    if (!s || !data || size < SWMP_PLAYER_SNAPSHOT_SIZE || data[0] >= SWMP_MAX_PEERS ||
        (data[1] & ~SWMP_PLAYER_STATE_KNOWN) || (data[ANIMATION_PHASE_AT] && !data[ANIMATION_ACTIVATION_AT]) ||
        (data[WEAPON_STATE_AT] > 7 && !(data[WEAPON_STATE_AT] & 4)) || data[RAGDOLL_AT] >= SWMP_POSE_COUNT) return 0;
    const uint8_t *mask = data + SWMP_PLAYER_SNAPSHOT_SIZE;
    if (data[RAGDOLL_AT] == SWMP_POSE_RIDER &&
        (size < SWMP_PLAYER_SNAPSHOT_SIZE + SWMP_RIDER_MASK_SIZE || !rider_mask_valid(mask))) return 0;
    size_t used = SWMP_PLAYER_SNAPSHOT_SIZE + pose_size(data[RAGDOLL_AT], mask);
    if (size < used) return 0;
    SwmpPlayerSnapshot decoded = {
        .peer_id = data[0],
        .flags = data[1],
        .action = get16(data + 2),
        .area_id = get32(data + 4),
        .phase_id = get32(data + 8),
        .health_q4 = get16(data + 36),
        .stamina_q4 = get16(data + 38),
        .equipment_revision = get32(data + 40),
        .nocked_arrow = data[NOCKED_ARROW_AT],
        .bow_animation = data[BOW_ANIMATION_AT],
        .shield_animation = data[SHIELD_ANIMATION_AT],
        .animation_activation = data[ANIMATION_ACTIVATION_AT],
        .animation_phase = data[ANIMATION_PHASE_AT],
        .sampled_ms = get32(data + SAMPLED_MS_AT),
        .held_materials = data[HELD_MATERIALS_AT],
        .warp_amount = data[WARP_AMOUNT_AT],
        .horse_gait = data[HORSE_GAIT_AT],
        .horse_phase = data[HORSE_PHASE_AT],
        .rune = data[RUNE_AT],
        .torch_lit = (data[WEAPON_STATE_AT] & 1) != 0,
        .weapon_in_hand = (data[WEAPON_STATE_AT] & 2) != 0,
        .weapon_blur = (data[WEAPON_STATE_AT] & 4) != 0,
        .blur_length = data[WEAPON_STATE_AT] >> 3,
        .ragdoll = data[RAGDOLL_AT],
    };
    for (int i = 0; i < 3; i++) decoded.position_mm[i] = (int32_t)get32(data + 12 + i * 4);
    for (int i = 0; i < 3; i++) decoded.rotation[i] = (int16_t)get16(data + 24 + i * 2);
    for (int i = 0; i < 3; i++) decoded.velocity_cm_s[i] = (int16_t)get16(data + 30 + i * 2);
    for (unsigned slot = 0; slot < SWMP_GEAR_SLOTS; slot++)
        if (decoded.flags & swmp_gear_pose_flag(slot))
            get_gear_pose(&decoded.gear_pose[slot], data + GEAR_POSES_AT + GEAR_POSE_SIZE * slot);
    if (decoded.nocked_arrow) get_gear_pose(&decoded.arrow_pose, data + ARROW_POSE_AT);
    if (decoded.horse_gait) get_gear_pose(&decoded.horse_pose, data + HORSE_POSE_AT);
    if (decoded.rune) get_gear_pose(&decoded.rune_pose, data + RUNE_POSE_AT);
    if (!gear_pose_valid(&decoded) || decoded.held_materials > SWMP_HELD_MATERIAL_LIMIT) return 0;
    if (decoded.ragdoll && !decoded.area_id) return 0;
    if (decoded.ragdoll == SWMP_POSE_RIDER) {
        memcpy(decoded.rider.mask, mask, SWMP_RIDER_MASK_SIZE);
        const uint8_t *p = mask + SWMP_RIDER_MASK_SIZE;
        for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++, p += 2) decoded.rider.root_mm[i / 3][i % 3] = (int16_t)get16(p);
        for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++) {
            if (!swmp_rider_bone(&decoded.rider, bone)) continue;
            decoded.rider.rotation[bone] = get32(p);
            p += 4;
        }
    }
    if (decoded.ragdoll == SWMP_POSE_RAGDOLL) {
        const uint8_t *p = data + SWMP_PLAYER_SNAPSHOT_SIZE;
        for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++)
            for (unsigned i = 0; i < 12; i++, p += 2) {
                int16_t value = (int16_t)get16(p);
                if (!ragdoll_component_valid(i, value)) return 0;
                decoded.bones[bone].matrix[i] = value;
            }
    }
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        SwmpItemPose *item = &decoded.items[i];
        const uint8_t *p = data + ITEM_POSES_AT + i * ITEM_POSE_SIZE;
        item->model = get32(p);
        item->instance = get16(p + 4);
        item->collectible = (p[18] & 1) != 0;
        item->released = (p[18] & 2) != 0;
        item->exploded = (p[18] & 4) != 0;
        item->carried_for = p[18] >> 3;
        if (!!item->model != !!item->instance || (item->model && !decoded.area_id) ||
            (p[18] && !item->model) || (item->collectible && !item->released) ||
            (item->exploded && (!item->released || item->collectible)) ||
            item->carried_for > SWMP_MAX_PEERS || (item->carried_for && item->collectible))
            return 0;
        if (!item->model) continue;
        for (unsigned axis = 0; axis < 3; axis++) {
            item->offset_cm[axis] = (int16_t)get16(p + 6 + 2 * axis);
            item->rotation[axis] = (int16_t)get16(p + 12 + 2 * axis);
        }
    }
    *s = decoded;
    return used;
}


static bool weather_valid(uint8_t type) {
    return type < SWMP_WEATHER_TYPES || type == SWMP_WEATHER_UNAVAILABLE;
}

static bool environment_valid(const SwmpEnvironment *e) {
    if (e->time_milli >= SWMP_DAY_MILLI || !weather_valid(e->weather)) return false;
    for (unsigned i = 0; i < SWMP_WEATHER_FORECAST_SLOTS; i++)
        if (!weather_valid(e->forecast[i])) return false;
    return true;
}

bool swmp_environment_encode(uint8_t out[SWMP_ENVIRONMENT_SIZE], const SwmpEnvironment *e) {
    if (!out || !e || !environment_valid(e)) return false;
    put32(out, e->time_milli);
    out[4] = e->weather;
    memcpy(out + 5, e->forecast, sizeof e->forecast);
    return true;
}

bool swmp_environment_decode(SwmpEnvironment *e, const uint8_t data[SWMP_ENVIRONMENT_SIZE]) {
    if (!e || !data) return false;
    SwmpEnvironment decoded = {.time_milli = get32(data), .weather = data[4]};
    memcpy(decoded.forecast, data + 5, sizeof decoded.forecast);
    if (!environment_valid(&decoded)) return false;
    *e = decoded;
    return true;
}

enum { HELLO_FIXED_SIZE = 90, WELCOME_FIXED_SIZE = 6 };

// Reject malformed UTF-8, embedded NUL, and C0/C1 controls. Lengths count bytes, not glyphs.
static bool text_valid(const uint8_t *text, size_t size) {
    if (!size) return false;
    for (size_t i = 0; i < size;) {
        uint32_t cp = text[i++];
        unsigned extra = 0;
        if (cp >= 0xc2 && cp <= 0xdf) extra = 1;
        else if (cp >= 0xe0 && cp <= 0xef) extra = 2;
        else if (cp >= 0xf0 && cp <= 0xf4) extra = 3;
        else if (cp >= 0x80) return false;
        if (size - i < extra) return false;
        if (extra) cp &= 0x7fu >> (extra + 1);
        for (unsigned j = 0; j < extra; j++) {
            uint8_t byte = text[i++];
            if ((byte & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (byte & 0x3f);
        }
        if (cp < 0x20 || (cp >= 0x7f && cp < 0xa0) ||
            (extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
            return false;
    }
    return true;
}

static size_t text_length(const char *text, size_t capacity) {
    size_t n = 0;
    while (n < capacity && text[n]) n++;
    return n < capacity && text_valid((const uint8_t *)text, n) ? n : 0;
}

bool swmp_player_name_valid(const char *name) {
    return name && text_length(name, SWMP_PLAYER_NAME_SIZE) != 0;
}

static bool put_text(uint8_t *out, size_t capacity, size_t *pos, const char *text, size_t limit) {
    size_t n = text_length(text, limit);
    if (!n || capacity - *pos < n + 1) return false;
    out[(*pos)++] = (uint8_t)n;
    memcpy(out + *pos, text, n);
    *pos += n;
    return true;
}

static bool get_text(char *text, size_t limit, const uint8_t *data, size_t size, size_t *pos) {
    if (*pos >= size) return false;
    size_t n = data[(*pos)++];
    if (n >= limit || size - *pos < n || !text_valid(data + *pos, n)) return false;
    memcpy(text, data + *pos, n);
    text[n] = 0;
    *pos += n;
    return true;
}

enum { EQUIPMENT_ARMOR_AT = 5 + 2 * SWMP_GEAR_SLOTS,
       EQUIPMENT_DYE_AT = EQUIPMENT_ARMOR_AT + 4 * SWMP_ARMOR_SLOTS,
       EQUIPMENT_SIZE = EQUIPMENT_DYE_AT + SWMP_ARMOR_SLOTS };

static bool client_id_valid(uint8_t id) {
    return id > SWMP_HOST_PEER && id < SWMP_MAX_PEERS;
}

// An action names an animation state, a spawn an actor, and a disarm or a taken weapon the weapon: printable ASCII,
// NUL-terminated. Other reactions leave it empty.
static bool horse_state_valid(const SwmpHorseState *h) {
    return h->id && h->origin < SWMP_MAX_PEERS && h->registered <= SWMP_MAX_PEERS && h->actor &&
        !(h->flags & ~SWMP_HORSE_FLAGS_KNOWN) && h->bone_count <= SWMP_HORSE_BONES &&
        (!(h->id & SWMP_HORSE_OWN_ID) || h->registered == h->origin + 1);
}

static bool horse_ids_unique(const SwmpHorseTable *t) {
    for (unsigned i = 0; i < t->count; i++)
        for (unsigned j = 0; j < i; j++)
            if (t->horses[i].id == t->horses[j].id && t->horses[i].origin == t->horses[j].origin) return false;
    return true;
}

size_t swmp_horse_table_encode(uint8_t *out, size_t capacity, const SwmpHorseTable *t) {
    if (!out || !t || !t->area_id || t->peer >= SWMP_MAX_PEERS || t->count > SWMP_HORSE_SLOTS ||
        !horse_ids_unique(t) || capacity < SWMP_HORSE_TABLE_HEADER_SIZE) return 0;
    out[0] = t->peer;
    out[1] = t->count;
    put32(out + 2, t->area_id);
    put32(out + 6, t->sampled_ms);
    size_t used = SWMP_HORSE_TABLE_HEADER_SIZE;
    for (unsigned i = 0; i < t->count; i++) {
        const SwmpHorseState *h = &t->horses[i];
        if (!horse_state_valid(h) || capacity - used < SWMP_HORSE_STATE_SIZE + 4u * h->bone_count) return 0;
        uint8_t *p = out + used;
        put16(p, h->id);
        const uint8_t bytes[] = {h->origin, h->claim, h->registered, h->flags, h->actor, h->mane, h->saddle, h->reins,
                                 h->state, h->warp_amount, h->warps, h->health, h->bone_count};
        memcpy(p + 2, bytes, sizeof bytes);
        put32(p + 15, h->placement);
        for (unsigned axis = 0; axis < 3; axis++) put32(p + 19 + axis * 4, (uint32_t)h->position_mm[axis]);
        put32(p + 31, h->rotation);
        for (unsigned k = 0; k < SWMP_POSE_ROOTS * 3; k++) put16(p + 35 + k * 2, (uint16_t)h->root_mm[k / 3][k % 3]);
        for (unsigned bone = 0; bone < h->bone_count; bone++) put32(p + SWMP_HORSE_STATE_SIZE + bone * 4, h->bones[bone]);
        used += SWMP_HORSE_STATE_SIZE + 4u * h->bone_count;
    }
    return used;
}

size_t swmp_horse_table_decode(SwmpHorseTable *table, const uint8_t *data, size_t size) {
    if (!table || !data || size < SWMP_HORSE_TABLE_HEADER_SIZE || data[0] >= SWMP_MAX_PEERS ||
        data[1] > SWMP_HORSE_SLOTS) return 0;
    SwmpHorseTable t = {.peer = data[0], .count = data[1], .area_id = get32(data + 2), .sampled_ms = get32(data + 6)};
    if (!t.area_id) return 0;
    size_t used = SWMP_HORSE_TABLE_HEADER_SIZE;
    for (unsigned i = 0; i < t.count; i++) {
        if (size - used < SWMP_HORSE_STATE_SIZE) return 0;
        const uint8_t *p = data + used;
        SwmpHorseState *h = &t.horses[i];
        *h = (SwmpHorseState){
            .id = get16(p), .origin = p[2], .claim = p[3], .registered = p[4], .flags = p[5], .actor = p[6], .mane = p[7],
            .saddle = p[8], .reins = p[9], .state = p[10], .warp_amount = p[11], .warps = p[12], .health = p[13],
            .bone_count = p[14], .placement = get32(p + 15), .rotation = get32(p + 31),
        };
        for (unsigned axis = 0; axis < 3; axis++) h->position_mm[axis] = (int32_t)get32(p + 19 + axis * 4);
        for (unsigned k = 0; k < SWMP_POSE_ROOTS * 3; k++) h->root_mm[k / 3][k % 3] = (int16_t)get16(p + 35 + k * 2);
        if (!horse_state_valid(h) || size - used < SWMP_HORSE_STATE_SIZE + 4u * h->bone_count) return 0;
        for (unsigned bone = 0; bone < h->bone_count; bone++) h->bones[bone] = get32(p + SWMP_HORSE_STATE_SIZE + bone * 4);
        used += SWMP_HORSE_STATE_SIZE + 4u * h->bone_count;
    }
    if (!horse_ids_unique(&t)) return 0;
    *table = t;
    return used;
}

static bool enemy_pose_valid(const SwmpEnemyPose *e) {
    return e->id && e->owner < SWMP_MAX_PEERS && e->family && !e->flags && e->bone_count > SWMP_POSE_ROOTS &&
        e->bone_count <= SWMP_ENEMY_POSE_BONES;
}

static bool enemy_pose_ids_unique(const SwmpEnemyPoseTable *t) {
    for (unsigned i = 0; i < t->count; i++)
        for (unsigned j = 0; j < i; j++)
            if (t->enemies[i].id == t->enemies[j].id && t->enemies[i].owner == t->enemies[j].owner) return false;
    return true;
}

size_t swmp_enemy_pose_table_encode(uint8_t *out, size_t capacity, const SwmpEnemyPoseTable *t) {
    if (!out || !t || !t->area_id || t->peer >= SWMP_MAX_PEERS || t->count > SWMP_ENEMY_POSE_SLOTS ||
        !enemy_pose_ids_unique(t) || capacity < SWMP_ENEMY_POSE_HEADER_SIZE) return 0;
    out[0] = t->peer;
    out[1] = t->count;
    put32(out + 2, t->area_id);
    put32(out + 6, t->sampled_ms);
    size_t used = SWMP_ENEMY_POSE_HEADER_SIZE;
    for (unsigned i = 0; i < t->count; i++) {
        const SwmpEnemyPose *e = &t->enemies[i];
        if (!enemy_pose_valid(e) || capacity - used < SWMP_ENEMY_POSE_STATE_SIZE + 4u * e->bone_count) return 0;
        uint8_t *p = out + used;
        put16(p, e->id);
        p[2] = e->owner;
        p[3] = e->flags;
        put32(p + 4, e->family);
        for (unsigned axis = 0; axis < 3; axis++) put32(p + 8 + axis * 4, (uint32_t)e->position_mm[axis]);
        put32(p + 20, e->rotation);
        p[24] = e->bone_count;
        for (unsigned k = 0; k < SWMP_POSE_ROOTS * 3; k++) put16(p + 25 + k * 2, (uint16_t)e->root_mm[k / 3][k % 3]);
        for (unsigned bone = 0; bone < e->bone_count; bone++)
            put32(p + SWMP_ENEMY_POSE_STATE_SIZE + bone * 4, e->bones[bone]);
        used += SWMP_ENEMY_POSE_STATE_SIZE + 4u * e->bone_count;
    }
    return used;
}

size_t swmp_enemy_pose_table_decode(SwmpEnemyPoseTable *table, const uint8_t *data, size_t size) {
    if (!table || !data || size < SWMP_ENEMY_POSE_HEADER_SIZE || data[0] >= SWMP_MAX_PEERS ||
        data[1] > SWMP_ENEMY_POSE_SLOTS) return 0;
    SwmpEnemyPoseTable t = {.peer = data[0], .count = data[1], .area_id = get32(data + 2), .sampled_ms = get32(data + 6)};
    if (!t.area_id) return 0;
    size_t used = SWMP_ENEMY_POSE_HEADER_SIZE;
    for (unsigned i = 0; i < t.count; i++) {
        if (size - used < SWMP_ENEMY_POSE_STATE_SIZE) return 0;
        const uint8_t *p = data + used;
        SwmpEnemyPose *e = &t.enemies[i];
        *e = (SwmpEnemyPose){.id = get16(p), .owner = p[2], .flags = p[3], .family = get32(p + 4),
                             .rotation = get32(p + 20), .bone_count = p[24]};
        for (unsigned axis = 0; axis < 3; axis++) e->position_mm[axis] = (int32_t)get32(p + 8 + axis * 4);
        for (unsigned k = 0; k < SWMP_POSE_ROOTS * 3; k++) e->root_mm[k / 3][k % 3] = (int16_t)get16(p + 25 + k * 2);
        if (!enemy_pose_valid(e) || size - used < SWMP_ENEMY_POSE_STATE_SIZE + 4u * e->bone_count) return 0;
        for (unsigned bone = 0; bone < e->bone_count; bone++)
            e->bones[bone] = get32(p + SWMP_ENEMY_POSE_STATE_SIZE + bone * 4);
        used += SWMP_ENEMY_POSE_STATE_SIZE + 4u * e->bone_count;
    }
    if (!enemy_pose_ids_unique(&t)) return 0;
    *table = t;
    return used;
}

static size_t enemy_action_length(const char action[SWMP_ENEMY_ACTION_SIZE]) {
    const char *end = memchr(action, 0, SWMP_ENEMY_ACTION_SIZE);
    return end ? (size_t)(end - action) : SWMP_ENEMY_ACTION_SIZE;
}

static bool valid_enemy_action(const SwmpEnemyHit *h) {
    size_t n = enemy_action_length(h->action);
    bool named = h->reaction == SWMP_ENEMY_REACTION_ACTION || h->reaction == SWMP_ENEMY_REACTION_SPAWN ||
        h->reaction == SWMP_ENEMY_REACTION_DISARM || h->reaction == SWMP_ENEMY_REACTION_TAKEN ||
        h->reaction == SWMP_ENEMY_REACTION_PLACED;
    if (n == SWMP_ENEMY_ACTION_SIZE || named != (n != 0)) return false;
    for (size_t i = 0; i < n; i++)
        if (h->action[i] < 0x21 || h->action[i] > 0x7e) return false;
    return true;
}

static bool valid_enemy_hit(const SwmpEnemyHit *h) {
    bool no_damage = h->reaction == SWMP_ENEMY_REACTION_STASIS || h->reaction == SWMP_ENEMY_REACTION_RELEASE ||
        h->reaction == SWMP_ENEMY_REACTION_NOTICE || h->reaction == SWMP_ENEMY_REACTION_ACTION ||
        h->reaction == SWMP_ENEMY_REACTION_SPAWN || h->reaction == SWMP_ENEMY_REACTION_DISARM ||
        h->reaction == SWMP_ENEMY_REACTION_TAKEN || h->reaction == SWMP_ENEMY_REACTION_PLACED;
    return valid_enemy_action(h) && h->id && h->family && (no_damage ? !h->damage : h->damage != 0) &&
        h->reaction < SWMP_ENEMY_REACTION_COUNT && h->attacker < SWMP_MAX_PEERS && h->owner < SWMP_MAX_PEERS &&
        ((h->reaction != SWMP_ENEMY_REACTION_SPAWN && h->reaction != SWMP_ENEMY_REACTION_PLACED) ||
         h->attacker == h->owner);
}

static bool valid_player_hit(const SwmpPlayerHit *h) {
    return h->attacker < SWMP_MAX_PEERS && h->target < SWMP_MAX_PEERS && h->attacker != h->target &&
        h->element < SWMP_PVP_ELEMENT_COUNT && h->source < SWMP_PVP_SOURCE_COUNT && h->damage <= SWMP_PVP_DAMAGE_MAX &&
        (h->damage || h->element != SWMP_PVP_ELEMENT_NONE) &&
        (h->source != SWMP_PVP_SOURCE_SPLASH || (!h->damage && h->element != SWMP_PVP_ELEMENT_NONE));
}

static bool valid_horse_hit(const SwmpHorseHit *h) {
    return h->attacker < SWMP_MAX_PEERS && h->target < SWMP_MAX_PEERS && h->attacker != h->target &&
        h->origin < SWMP_MAX_PEERS && h->id && h->damage;
}

static bool enemy_state_valid(const SwmpEnemyState *e) {
    return e->id && e->family && e->owner < SWMP_MAX_PEERS && !(e->flags & ~SWMP_ENEMY_FLAGS_KNOWN);
}

static bool enemy_ids_unique(const SwmpEnemyTable *t) {
    for (unsigned i = 0; i < t->count; i++)
        for (unsigned j = 0; j < i; j++)
            if (t->enemies[i].id == t->enemies[j].id && t->enemies[i].owner == t->enemies[j].owner) return false;
    return true;
}

size_t swmp_enemy_table_encode(uint8_t *out, size_t capacity, const SwmpEnemyTable *t) {
    if (!out || !t || !t->area_id || t->count > SWMP_ENEMY_SLOTS || t->killed_count > SWMP_ENEMY_KILLED_SLOTS ||
        !enemy_ids_unique(t)) return 0;
    size_t size = SWMP_ENEMY_TABLE_HEADER_SIZE + t->count * SWMP_ENEMY_STATE_SIZE + t->killed_count * 4u;
    if (capacity < size) return 0;
    put32(out, t->area_id);
    put32(out + 4, t->blood_moon_milli);
    out[8] = t->blood_moons;
    out[9] = t->count;
    out[10] = t->killed_count;
    for (unsigned i = 0; i < t->count; i++) {
        const SwmpEnemyState *e = &t->enemies[i];
        if (!enemy_state_valid(e)) return 0;
        uint8_t *p = out + SWMP_ENEMY_TABLE_HEADER_SIZE + i * SWMP_ENEMY_STATE_SIZE;
        put16(p, e->id);
        put32(p + 2, e->family);
        for (unsigned axis = 0; axis < 3; axis++) put32(p + 6 + axis * 4, (uint32_t)e->position_mm[axis]);
        put16(p + 18, (uint16_t)e->yaw);
        put16(p + 20, e->health);
        p[22] = e->flags;
        p[23] = e->owner;
        put32(p + 24, e->placement);
    }
    for (unsigned i = 0; i < t->killed_count; i++) {
        if (!t->killed[i]) return 0;
        put32(out + SWMP_ENEMY_TABLE_HEADER_SIZE + t->count * SWMP_ENEMY_STATE_SIZE + i * 4, t->killed[i]);
    }
    return size;
}

bool swmp_enemy_table_decode(SwmpEnemyTable *table, const uint8_t *data, size_t size) {
    if (!table || !data || size < SWMP_ENEMY_TABLE_HEADER_SIZE) return false;
    SwmpEnemyTable t = {.area_id = get32(data), .blood_moon_milli = get32(data + 4), .blood_moons = data[8],
                        .count = data[9], .killed_count = data[10]};
    if (!t.area_id || t.count > SWMP_ENEMY_SLOTS || t.killed_count > SWMP_ENEMY_KILLED_SLOTS ||
        size != SWMP_ENEMY_TABLE_HEADER_SIZE + t.count * SWMP_ENEMY_STATE_SIZE + t.killed_count * 4u) return false;
    for (unsigned i = 0; i < t.count; i++) {
        const uint8_t *p = data + SWMP_ENEMY_TABLE_HEADER_SIZE + i * SWMP_ENEMY_STATE_SIZE;
        SwmpEnemyState *e = &t.enemies[i];
        e->id = get16(p);
        e->family = get32(p + 2);
        for (unsigned axis = 0; axis < 3; axis++) e->position_mm[axis] = (int32_t)get32(p + 6 + axis * 4);
        e->yaw = (int16_t)get16(p + 18);
        e->health = get16(p + 20);
        e->flags = p[22];
        e->owner = p[23];
        e->placement = get32(p + 24);
        if (!enemy_state_valid(e)) return false;
    }
    if (!enemy_ids_unique(&t)) return false;
    for (unsigned i = 0; i < t.killed_count; i++) {
        t.killed[i] = get32(data + SWMP_ENEMY_TABLE_HEADER_SIZE + t.count * SWMP_ENEMY_STATE_SIZE + i * 4);
        if (!t.killed[i]) return false;
    }
    *table = t;
    return true;
}

static bool valid_pickup(const SwmpPickup *p) {
    bool gear_grant = p->result == SWMP_PICKUP_GRANTED && p->model <= UINT16_MAX &&
        swmp_gear_family((uint16_t)p->model) != SWMP_GEAR_FAMILY_NONE;
    bool state_valid = gear_grant ? p->durability && p->durability <= SWMP_PICKUP_MAX_DURABILITY &&
        (p->modifier_flags || !p->modifier_value) :
        !p->durability && !p->modifier_flags && !p->modifier_value;
    return p->request && p->model && p->instance && p->owner < SWMP_MAX_PEERS &&
        p->collector < SWMP_MAX_PEERS && p->owner != p->collector &&
        p->slot < SWMP_ITEM_SLOTS && p->result <= SWMP_PICKUP_DENIED && state_valid;
}

bool swmp_control_encode(uint8_t *out, size_t capacity, size_t *size, SwmpMessageType type, const SwmpControl *m) {
    if (!size || (type != SWMP_MSG_START && (!out || !m))) return false;
    size_t pos = 0;
    switch (type) {
    case SWMP_MSG_HELLO: {
        const SwmpCompatibility *c = &m->hello.compatibility;
        if (capacity < HELLO_FIXED_SIZE || !c->protocol || (c->required_features & ~c->features)) return false;
        put16(out, c->protocol);
        for (int i = 0; i < 3; i++) {
            put16(out + 2 + i * 2, c->mod_version[i]);
            put16(out + 8 + i * 2, c->game_version[i]);
        }
        memcpy(out + 14, c->savage_build, sizeof c->savage_build);
        memcpy(out + 34, c->game_build, sizeof c->game_build);
        put32(out + 66, c->features);
        put32(out + 70, c->required_features);
        memcpy(out + 74, m->hello.binding, SWMP_BINDING_SIZE);
        pos = HELLO_FIXED_SIZE;
        if (!put_text(out, capacity, &pos, m->hello.name, SWMP_PLAYER_NAME_SIZE)) return false;
        break;
    }
    case SWMP_MSG_WELCOME:
        if (capacity < WELCOME_FIXED_SIZE || !client_id_valid(m->welcome.local_peer) ||
            !m->welcome.names[SWMP_HOST_PEER][0] || !m->welcome.names[m->welcome.local_peer][0])
            return false;
        out[0] = m->welcome.local_peer;
        out[1] = m->welcome.playing;
        put32(out + 2, m->welcome.features);
        pos = WELCOME_FIXED_SIZE;
        for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++) {
            if (!m->welcome.names[i][0]) continue;
            if (pos == capacity) return false;
            out[pos++] = i;
            if (!put_text(out, capacity, &pos, m->welcome.names[i], SWMP_PLAYER_NAME_SIZE)) return false;
        }
        break;
    case SWMP_MSG_REJECT:
        if (!capacity || m->reject.code <= SWMP_REJECT_NONE || m->reject.code > SWMP_REJECT_INVALID) return false;
        out[pos++] = (uint8_t)m->reject.code;
        if (!put_text(out, capacity, &pos, m->reject.text, SWMP_REJECT_TEXT_SIZE)) return false;
        break;
    case SWMP_MSG_PEER_JOINED:
    case SWMP_MSG_PEER_LEFT:
        if (!capacity || !client_id_valid(m->peer.id)) return false;
        out[pos++] = m->peer.id;
        if (type == SWMP_MSG_PEER_JOINED &&
            !put_text(out, capacity, &pos, m->peer.name, SWMP_PLAYER_NAME_SIZE)) return false;
        break;
    case SWMP_MSG_START:
        break;
    case SWMP_MSG_EQUIPMENT:
        if (capacity < EQUIPMENT_SIZE || m->equipment.peer >= SWMP_MAX_PEERS ||
            !swmp_gear_set_valid(m->equipment.state.gear) || !m->equipment.state.revision) return false;
        out[0] = m->equipment.peer;
        put32(out + 1, m->equipment.state.revision);
        for (unsigned i = 0; i < SWMP_GEAR_SLOTS; i++)
            put16(out + 5 + i * 2, m->equipment.state.gear.id[i]);
        for (unsigned i = 0; i < SWMP_ARMOR_SLOTS; i++)
            put32(out + EQUIPMENT_ARMOR_AT + i * 4, m->equipment.state.gear.armor[i]);
        memcpy(out + EQUIPMENT_DYE_AT, m->equipment.state.gear.armor_dye, SWMP_ARMOR_SLOTS);
        pos = EQUIPMENT_SIZE;
        break;
    case SWMP_MSG_ITEM_PICKUP:
        if (capacity < SWMP_PICKUP_SIZE || !valid_pickup(&m->pickup)) return false;
        put64(out, m->pickup.request);
        put32(out + 8, m->pickup.model);
        put16(out + 12, m->pickup.instance);
        out[14] = m->pickup.owner;
        out[15] = m->pickup.collector;
        out[16] = m->pickup.slot;
        out[17] = m->pickup.result;
        put32(out + 18, m->pickup.durability);
        put32(out + 22, m->pickup.modifier_flags);
        put32(out + 26, m->pickup.modifier_value);
        pos = SWMP_PICKUP_SIZE;
        break;
    case SWMP_MSG_DAMAGE_REQUEST:
    case SWMP_MSG_DAMAGE_APPLIED:
        if (capacity < SWMP_ENEMY_HIT_SIZE || !valid_enemy_hit(&m->enemy_hit)) return false;
        put32(out, m->enemy_hit.family);
        put16(out + 4, m->enemy_hit.id);
        put16(out + 6, m->enemy_hit.damage);
        out[8] = m->enemy_hit.reaction;
        out[9] = m->enemy_hit.attacker;
        out[10] = m->enemy_hit.owner;
        for (unsigned axis = 0; axis < 3; axis++) put32(out + 11 + axis * 4, (uint32_t)m->enemy_hit.position_mm[axis]);
        memset(out + 23, 0, SWMP_ENEMY_ACTION_SIZE);
        memcpy(out + 23, m->enemy_hit.action, enemy_action_length(m->enemy_hit.action));
        pos = SWMP_ENEMY_HIT_SIZE;
        break;
    case SWMP_MSG_HORSE_HIT:
        if (capacity < SWMP_HORSE_HIT_SIZE || !valid_horse_hit(&m->horse_hit)) return false;
        out[0] = m->horse_hit.attacker;
        out[1] = m->horse_hit.target;
        out[2] = m->horse_hit.origin;
        out[3] = m->horse_hit.damage;
        put16(out + 4, m->horse_hit.id);
        pos = SWMP_HORSE_HIT_SIZE;
        break;
    case SWMP_MSG_PLAYER_HIT:
        if (capacity < SWMP_PLAYER_HIT_SIZE || !valid_player_hit(&m->player_hit)) return false;
        out[0] = m->player_hit.attacker;
        out[1] = m->player_hit.target;
        out[2] = m->player_hit.element;
        out[3] = m->player_hit.source;
        put16(out + 4, m->player_hit.damage);
        for (unsigned axis = 0; axis < 3; axis++) put32(out + 6 + axis * 4, (uint32_t)m->player_hit.position_mm[axis]);
        pos = SWMP_PLAYER_HIT_SIZE;
        break;
    case SWMP_MSG_PING:
    case SWMP_MSG_PONG:
        if (capacity < 8) return false;
        put64(out, m->ping_token);
        pos = 8;
        break;
    default:
        return false;
    }
    *size = pos;
    return true;
}

bool swmp_control_decode(SwmpControl *msg, SwmpMessageType type, const uint8_t *data, size_t size) {
    if (!msg || (!data && size) || size > SWMP_CONTROL_MAX_SIZE) return false;
    SwmpControl m = {0};
    size_t pos = 0;
    switch (type) {
    case SWMP_MSG_HELLO: {
        if (size < HELLO_FIXED_SIZE) return false;
        SwmpCompatibility *c = &m.hello.compatibility;
        c->protocol = get16(data);
        for (int i = 0; i < 3; i++) {
            c->mod_version[i] = get16(data + 2 + i * 2);
            c->game_version[i] = get16(data + 8 + i * 2);
        }
        memcpy(c->savage_build, data + 14, sizeof c->savage_build);
        memcpy(c->game_build, data + 34, sizeof c->game_build);
        c->features = get32(data + 66);
        c->required_features = get32(data + 70);
        memcpy(m.hello.binding, data + 74, SWMP_BINDING_SIZE);
        pos = HELLO_FIXED_SIZE;
        if (!c->protocol || (c->required_features & ~c->features) ||
            !get_text(m.hello.name, SWMP_PLAYER_NAME_SIZE, data, size, &pos)) return false;
        break;
    }
    case SWMP_MSG_WELCOME:
        if (size < WELCOME_FIXED_SIZE || !client_id_valid(data[0]) || data[1] > 1) return false;
        m.welcome.local_peer = data[0];
        m.welcome.playing = data[1] != 0;
        m.welcome.features = get32(data + 2);
        pos = WELCOME_FIXED_SIZE;
        while (pos < size) {
            uint8_t id = data[pos++];
            if (id >= SWMP_MAX_PEERS || m.welcome.names[id][0] ||
                !get_text(m.welcome.names[id], SWMP_PLAYER_NAME_SIZE, data, size, &pos)) return false;
        }
        if (!m.welcome.names[SWMP_HOST_PEER][0] || !m.welcome.names[m.welcome.local_peer][0]) return false;
        break;
    case SWMP_MSG_REJECT:
        if (!size || !data[0] || data[0] > SWMP_REJECT_INVALID) return false;
        m.reject.code = (SwmpRejectCode)data[pos++];
        if (!get_text(m.reject.text, SWMP_REJECT_TEXT_SIZE, data, size, &pos)) return false;
        break;
    case SWMP_MSG_PEER_JOINED:
    case SWMP_MSG_PEER_LEFT:
        if (!size || !client_id_valid(data[0])) return false;
        m.peer.id = data[pos++];
        if (type == SWMP_MSG_PEER_JOINED &&
            !get_text(m.peer.name, SWMP_PLAYER_NAME_SIZE, data, size, &pos)) return false;
        break;
    case SWMP_MSG_START:
        break;
    case SWMP_MSG_EQUIPMENT:
        if (size != EQUIPMENT_SIZE || data[0] >= SWMP_MAX_PEERS) return false;
        m.equipment.peer = data[0];
        m.equipment.state.revision = get32(data + 1);
        for (unsigned i = 0; i < SWMP_GEAR_SLOTS; i++)
            m.equipment.state.gear.id[i] = get16(data + 5 + i * 2);
        for (unsigned i = 0; i < SWMP_ARMOR_SLOTS; i++)
            m.equipment.state.gear.armor[i] = get32(data + EQUIPMENT_ARMOR_AT + i * 4);
        memcpy(m.equipment.state.gear.armor_dye, data + EQUIPMENT_DYE_AT, SWMP_ARMOR_SLOTS);
        if (!m.equipment.state.revision || !swmp_gear_set_valid(m.equipment.state.gear)) return false;
        pos = size;
        break;
    case SWMP_MSG_ITEM_PICKUP:
        if (size != SWMP_PICKUP_SIZE) return false;
        m.pickup = (SwmpPickup){.request = get64(data), .model = get32(data + 8), .instance = get16(data + 12),
                               .owner = data[14], .collector = data[15], .slot = data[16], .result = data[17],
                               .durability = get32(data + 18), .modifier_flags = get32(data + 22),
                               .modifier_value = get32(data + 26)};
        if (!valid_pickup(&m.pickup)) return false;
        pos = size;
        break;
    case SWMP_MSG_DAMAGE_REQUEST:
    case SWMP_MSG_DAMAGE_APPLIED:
        if (size != SWMP_ENEMY_HIT_SIZE) return false;
        m.enemy_hit = (SwmpEnemyHit){.family = get32(data), .id = get16(data + 4), .damage = get16(data + 6),
                                     .reaction = data[8], .attacker = data[9], .owner = data[10]};
        for (unsigned axis = 0; axis < 3; axis++) m.enemy_hit.position_mm[axis] = (int32_t)get32(data + 11 + axis * 4);
        memcpy(m.enemy_hit.action, data + 23, SWMP_ENEMY_ACTION_SIZE);
        if (!valid_enemy_hit(&m.enemy_hit)) return false;
        pos = size;
        break;
    case SWMP_MSG_HORSE_HIT:
        if (size != SWMP_HORSE_HIT_SIZE) return false;
        m.horse_hit = (SwmpHorseHit){.attacker = data[0], .target = data[1], .origin = data[2], .damage = data[3],
                                     .id = get16(data + 4)};
        if (!valid_horse_hit(&m.horse_hit)) return false;
        pos = size;
        break;
    case SWMP_MSG_PLAYER_HIT:
        if (size != SWMP_PLAYER_HIT_SIZE) return false;
        m.player_hit = (SwmpPlayerHit){.attacker = data[0], .target = data[1], .element = data[2], .source = data[3],
                                       .damage = get16(data + 4)};
        for (unsigned axis = 0; axis < 3; axis++) m.player_hit.position_mm[axis] = (int32_t)get32(data + 6 + axis * 4);
        if (!valid_player_hit(&m.player_hit)) return false;
        pos = size;
        break;
    case SWMP_MSG_PING:
    case SWMP_MSG_PONG:
        if (size != 8) return false;
        m.ping_token = get64(data);
        pos = 8;
        break;
    default:
        return false;
    }
    if (pos != size) return false;
    *msg = m;
    return true;
}
