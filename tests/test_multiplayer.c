#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "lobby.h"
#include "mock_transport.h"

static int failures;

#define CHECK(x) do {                                                                                                  \
    if (!(x)) {                                                                                                        \
        fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #x);                                        \
        failures++;                                                                                                    \
    }                                                                                                                  \
} while (0)

static void packet_test(void) {
    uint8_t packet[SWMP_PACKET_HEADER_SIZE + 3] = {};
    SwmpPacketHeader in = {
        .version = SWMP_PROTOCOL_VERSION,
        .type = SWMP_MSG_PLAYER_SNAPSHOT,
        .flags = SWMP_FLAG_CRITICAL,
        .payload_size = 3,
        .session_id = UINT64_C(0x0123456789abcdef),
        .sender_peer = 3,
        .channel = SWMP_CHANNEL_STATE,
        .sequence = UINT32_C(0x10203040),
        .tick = UINT32_C(0xa0b0c0d0),
    };
    CHECK(swmp_packet_encode(packet, sizeof packet, &in) == SWMP_PACKET_OK);
    const uint8_t expected[] = {
        0x53, 0x57, 0x4d, 0x50, 0, SWMP_PROTOCOL_VERSION, 16, 4, 0, 0, 0, 3,
        0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 3, 1, 0, 0,
        0x10, 0x20, 0x30, 0x40, 0xa0, 0xb0, 0xc0, 0xd0,
    };
    CHECK(!memcmp(packet, expected, sizeof expected));
    SwmpPacketHeader out = {};
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_OK);
    CHECK(out.version == in.version && out.type == in.type && out.flags == in.flags);
    CHECK(out.payload_size == in.payload_size && out.session_id == in.session_id);
    CHECK(out.sender_peer == in.sender_peer && out.channel == in.channel);
    CHECK(out.sequence == in.sequence && out.tick == in.tick);

    CHECK(swmp_packet_decode(&out, packet, SWMP_PACKET_HEADER_SIZE) == SWMP_PACKET_SIZE_MISMATCH);
    packet[0] = 0;
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_BAD_MAGIC);
    packet[0] = 0x53;
    packet[5] = 12;
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_BAD_VERSION);
    packet[5] = SWMP_PROTOCOL_VERSION;
    packet[21] = SWMP_CHANNEL_COUNT;
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_BAD_CHANNEL);
    packet[21] = SWMP_CHANNEL_CONTROL;
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_BAD_CHANNEL);
    packet[21] = SWMP_CHANNEL_STATE;
    packet[7] = SWMP_FLAG_REQUEST | SWMP_FLAG_RESPONSE;
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_BAD_FLAGS);
    packet[7] = SWMP_FLAG_CRITICAL;
    packet[22] = 1;
    CHECK(swmp_packet_decode(&out, packet, sizeof packet) == SWMP_PACKET_BAD_RESERVED);

    SwmpPacketHeader hello = in;
    hello.type = SWMP_MSG_HELLO;
    hello.sender_peer = SWMP_UNASSIGNED_PEER;
    hello.channel = SWMP_CHANNEL_CONTROL;
    CHECK(swmp_packet_encode(packet, sizeof packet, &hello) == SWMP_PACKET_OK);
    hello.type = SWMP_MSG_PING;
    CHECK(swmp_packet_encode(packet, sizeof packet, &hello) == SWMP_PACKET_BAD_PEER);
}

static void snapshot_test(void) {
    SwmpPlayerSnapshot in = {
        .peer_id = 7,
        .flags = SWMP_PLAYER_GROUNDED | SWMP_PLAYER_GUARDING | SWMP_PLAYER_WEAPON_POSE |
                 SWMP_PLAYER_SHIELD_POSE | SWMP_PLAYER_BOW_POSE,
        .action = 0x1234,
        .area_id = 0x89abcdef,
        .phase_id = 42,
        .position_mm = {INT32_MIN, -123456, INT32_MAX},
        .rotation = {INT16_MIN, -12, INT16_MAX},
        .velocity_cm_s = {-3000, 0, 3000},
        .health_q4 = 120,
        .stamina_q4 = 400,
        .equipment_revision = 0xfedcba98,
        .gear_pose = {
            [SWMP_GEAR_WEAPON] = {.offset_mm = {-750, 1400, 900}, .rotation = {INT16_MIN, 26728, INT16_MAX}},
            [SWMP_GEAR_SHIELD] = {.offset_mm = {130, 1030, -650}, .rotation = {-1000, 0, 1000}},
            [SWMP_GEAR_BOW] = {.offset_mm = {3000, -3000, 26}, .rotation = {300, 40, -600}},
        },
        .nocked_arrow = SWMP_ARROW_NORMAL,
        .bow_animation = SWMP_BOW_ANIM_DRAW,
        .shield_animation = SWMP_SHIELD_ANIM_EQUIP_ON,
        .animation_activation = 37,
        .animation_phase = 128,
        .sampled_ms = UINT32_C(0x12345678),
        .held_materials = 5,
        .warp_amount = 163,
        .horse_gait = SWMP_HORSE_CANTER,
        .horse_phase = 165,
        .horse_pose = {.offset_mm = {100, -1975, -40}, .rotation = {450, -720, 3}},
        .rune = SWMP_RUNE_STASIS,
        .torch_lit = true,
        .weapon_in_hand = true,
        .weapon_blur = true,
        .blur_length = 9,
        .rune_pose = {.offset_mm = {260, 1230, 410}, .rotation = {-120, 500, 3500}},
        .arrow_pose = {.offset_mm = {-280, 1280, 450}, .rotation = {-649, -3610, 16003}},
        .items = {
            [0] = {.model = UINT32_C(0xa1b2c3d4), .instance = 0x12fe,
                   .offset_cm = {-97, 131, 20}, .rotation = {INT16_MIN, -80, INT16_MAX},
                   .collectible = true, .released = true},
            [SWMP_ITEM_SLOTS - 1] = {.model = SWMP_GEAR_ID(SPEAR, 2), .instance = 0x2201,
                                     .offset_cm = {4050, -600, 2900}, .rotation = {45, 7000, -1}},
        },
    };
    uint8_t data[SWMP_PLAYER_SNAPSHOT_SIZE];
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    SwmpPlayerSnapshot out = {};
    CHECK(swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(out.peer_id == in.peer_id && out.flags == in.flags && out.action == in.action);
    CHECK(out.area_id == in.area_id && out.phase_id == in.phase_id);
    CHECK(out.sampled_ms == in.sampled_ms);
    CHECK(out.animation_activation == in.animation_activation && out.animation_phase == in.animation_phase);
    CHECK(data[82] == 37 && data[83] == 128 && data[96] == 0x12 && data[99] == 0x78);
    CHECK(!memcmp(out.position_mm, in.position_mm, sizeof in.position_mm));
    CHECK(!memcmp(out.rotation, in.rotation, sizeof in.rotation));
    CHECK(!memcmp(out.velocity_cm_s, in.velocity_cm_s, sizeof in.velocity_cm_s));
    CHECK(out.health_q4 == in.health_q4 && out.stamina_q4 == in.stamina_q4);
    CHECK(out.equipment_revision == in.equipment_revision);
    CHECK(out.nocked_arrow == in.nocked_arrow);
    CHECK(data[81] == SWMP_BOW_ANIM_DRAW && out.bow_animation == in.bow_animation);
    CHECK(data[100] == SWMP_SHIELD_ANIM_EQUIP_ON && out.shield_animation == in.shield_animation);
    const uint8_t first_item[] = {0xa1, 0xb2, 0xc3, 0xd4, 0x12, 0xfe, 0xff, 0x9f, 0, 131, 0, 20,
                                  0x80, 0, 0xff, 0xb0, 0x7f, 0xff, 3};
    CHECK(data[101] == 5 && out.held_materials == 5);
    CHECK(data[102 + SWMP_ITEM_SLOTS * sizeof first_item] == 163 && out.warp_amount == 163);
    CHECK(out.horse_gait == in.horse_gait && out.horse_phase == in.horse_phase);
    CHECK(!memcmp(out.horse_pose.offset_mm, in.horse_pose.offset_mm, sizeof in.horse_pose.offset_mm));
    CHECK(!memcmp(out.horse_pose.rotation, in.horse_pose.rotation, sizeof in.horse_pose.rotation));
    CHECK(out.rune == in.rune && out.torch_lit == in.torch_lit && out.weapon_in_hand == in.weapon_in_hand &&
          out.weapon_blur == in.weapon_blur && out.blur_length == in.blur_length);
    CHECK(!memcmp(out.rune_pose.offset_mm, in.rune_pose.offset_mm, sizeof in.rune_pose.offset_mm));
    CHECK(!memcmp(out.rune_pose.rotation, in.rune_pose.rotation, sizeof in.rune_pose.rotation));
    CHECK(data[SWMP_PLAYER_SNAPSHOT_SIZE - 14] == (7 | 9 << 3));
    // Bits 0 to 2 are the torch, the held weapon and its trail. The trail length needs the trail.
    data[SWMP_PLAYER_SNAPSHOT_SIZE - 14] = 8;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    data[SWMP_PLAYER_SNAPSHOT_SIZE - 14] = 7 | 9 << 3;
    data[SWMP_PLAYER_SNAPSHOT_SIZE - 29] = SWMP_HORSE_NONE;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    in.horse_gait = SWMP_HORSE_GAIT_COUNT;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.horse_gait = SWMP_HORSE_CANTER;
    in.horse_pose.offset_mm[1] = INT16_MIN;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.horse_pose.offset_mm[1] = -1975;
    in.rune = SWMP_RUNE_COUNT;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.rune = SWMP_RUNE_STASIS;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    CHECK(!memcmp(data + 102, first_item, sizeof first_item));
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        CHECK(out.items[i].model == in.items[i].model && out.items[i].instance == in.items[i].instance);
        CHECK(out.items[i].collectible == in.items[i].collectible);
        CHECK(out.items[i].released == in.items[i].released);
        CHECK(!memcmp(out.items[i].offset_cm, in.items[i].offset_cm, sizeof in.items[i].offset_cm));
        CHECK(!memcmp(out.items[i].rotation, in.items[i].rotation, sizeof in.items[i].rotation));
    }
    data[120] = 2;
    CHECK(swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(out.items[0].released && !out.items[0].collectible);
    data[120] = 1;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    data[120] = 4;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    data[120] = 3;
    data[106] = data[107] = 0;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    in.items[0].instance = 0;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.items[0].instance = 0x12fe;
    in.items[0].released = false;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.items[0].released = true;
    // A detonated Remote Bomb, and the pose of a peer's bomb this player carries.
    in.items[0].collectible = false;
    in.items[0].exploded = true;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    CHECK(data[120] == 6);
    CHECK(swmp_player_snapshot_decode(&out, data, sizeof data) && out.items[0].exploded && out.items[0].released);
    in.items[0].released = false;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.items[0].released = true;
    in.items[0].exploded = false;
    in.items[0].carried_for = SWMP_MAX_PEERS;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    CHECK(data[120] == (2 | SWMP_MAX_PEERS << 3));
    CHECK(swmp_player_snapshot_decode(&out, data, sizeof data) && out.items[0].carried_for == SWMP_MAX_PEERS);
    data[120] = 2 | (SWMP_MAX_PEERS + 1) << 3;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    data[120] = 1 << 3 | 3;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    // A peer that broke the owner's Cryonis pillar.
    in.items[0].exploded = true;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    CHECK(data[120] == (6 | SWMP_MAX_PEERS << 3));
    CHECK(swmp_player_snapshot_decode(&out, data, sizeof data) && out.items[0].exploded &&
          out.items[0].carried_for == SWMP_MAX_PEERS);
    in.items[0].exploded = false;
    in.items[0].carried_for = SWMP_MAX_PEERS + 1;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.items[0].carried_for = 0;
    in.items[0].collectible = true;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    CHECK(swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(!memcmp(out.arrow_pose.offset_mm, in.arrow_pose.offset_mm, sizeof in.arrow_pose.offset_mm));
    CHECK(!memcmp(out.arrow_pose.rotation, in.arrow_pose.rotation, sizeof in.arrow_pose.rotation));
    for (unsigned i = 0; i < SWMP_GEAR_SLOTS; i++) {
        CHECK(!memcmp(out.gear_pose[i].offset_mm, in.gear_pose[i].offset_mm, sizeof in.gear_pose[i].offset_mm));
        CHECK(!memcmp(out.gear_pose[i].rotation, in.gear_pose[i].rotation, sizeof in.gear_pose[i].rotation));
    }
    for (uint8_t arrow = SWMP_ARROW_FIRE; arrow < SWMP_ARROW_COUNT; arrow++) {
        in.nocked_arrow = arrow;
        CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
        CHECK(data[80] == arrow);
        CHECK(swmp_player_snapshot_decode(&out, data, sizeof data));
        CHECK(out.nocked_arrow == arrow && out.arrow_pose.offset_mm[0] == -280);
    }
    in.nocked_arrow = SWMP_ARROW_COUNT;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.nocked_arrow = SWMP_ARROW_NORMAL;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[68] = 0x7f;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[80] = 255;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[81] = SWMP_BOW_ANIM_COUNT;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[100] = SWMP_SHIELD_ANIM_COUNT;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    data[100] = SWMP_SHIELD_ANIM_EQUIP_ON;
    data[1] &= ~SWMP_PLAYER_SHIELD_POSE;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    in.flags &= ~SWMP_PLAYER_SHIELD_POSE;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.flags |= SWMP_PLAYER_SHIELD_POSE;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[82] = 0;  // a phase requires an activation
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    in.animation_activation = 0;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.animation_phase = 0;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[84] = 0x7f;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[1] &= ~SWMP_PLAYER_BOW_POSE;
    data[81] = SWMP_BOW_ANIM_NONE;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    data[80] = SWMP_ARROW_NONE;
    data[81] = SWMP_BOW_ANIM_DRAW;
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    data[1] = SWMP_PLAYER_BOW_POSE;
    memset(data + 40, 0, 4);
    CHECK(!swmp_player_snapshot_decode(&out, data, sizeof data));
    in.equipment_revision = 0;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.equipment_revision = 1;
    in.nocked_arrow = SWMP_ARROW_NONE;
    in.bow_animation = SWMP_BOW_ANIM_COUNT;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.bow_animation = SWMP_BOW_ANIM_DRAW;
    in.flags &= ~SWMP_PLAYER_BOW_POSE;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &in));
    in.bow_animation = SWMP_BOW_ANIM_NONE;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &in));
    CHECK(!memcmp(data + 80, (const uint8_t[16]){0}, 16));
}

static SwmpPacketHeader peer_packet(const SwmpSession *s, uint8_t peer, uint32_t sequence) {
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION,
        .type = SWMP_MSG_PLAYER_SNAPSHOT,
        .session_id = s->session_id,
        .sender_peer = peer,
        .channel = SWMP_CHANNEL_STATE,
        .sequence = sequence,
    };
    return h;
}

static void ragdoll_snapshot_test(void) {
    SwmpPlayerSnapshot sample = {.peer_id = 1, .area_id = 1, .ragdoll = true};
    for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++) {
        sample.bones[bone].matrix[0] = sample.bones[bone].matrix[4] =
            sample.bones[bone].matrix[8] = SWMP_RAGDOLL_BASIS_SCALE;
        sample.bones[bone].matrix[9] = -(int16_t)bone;
    }
    uint8_t data[SWMP_PLAYER_SNAPSHOT_MAX_SIZE];
    CHECK(!swmp_player_snapshot_encode(data, sizeof data - 1, &sample));
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &sample) == sizeof data);
    SwmpPlayerSnapshot decoded;
    CHECK(swmp_player_snapshot_decode(&decoded, data, sizeof data) == sizeof data);
    CHECK(decoded.ragdoll && !memcmp(sample.bones, decoded.bones, sizeof sample.bones));
    CHECK(!swmp_player_snapshot_decode(&decoded, data, sizeof data - 1));
    data[SWMP_PLAYER_SNAPSHOT_SIZE] = 0x7f;
    CHECK(!swmp_player_snapshot_decode(&decoded, data, sizeof data));
    sample.bones[0].matrix[9] = SWMP_RAGDOLL_OFFSET_LIMIT_MM + 1;
    CHECK(!swmp_player_snapshot_encode(data, sizeof data, &sample));
    sample.ragdoll = false;
    CHECK(swmp_player_snapshot_encode(data, sizeof data, &sample) == SWMP_PLAYER_SNAPSHOT_SIZE);
    CHECK(swmp_player_snapshot_decode(&decoded, data, sizeof data) == SWMP_PLAYER_SNAPSHOT_SIZE);
    CHECK(!decoded.ragdoll);
}

static void host_session_test(void) {
    SwmpSession s;
    swmp_session_init(&s);
    CHECK(s.state == SWMP_SESSION_OFFLINE && swmp_session_peer_count(&s) == 0);
    CHECK(!swmp_session_host(&s, 0, "Host"));
    CHECK(swmp_session_host(&s, 0x1234, "Host"));
    CHECK(s.role == SWMP_ROLE_HOST && s.state == SWMP_SESSION_LOBBY);
    CHECK(s.local_peer == SWMP_HOST_PEER && swmp_session_peer_count(&s) == 1);
    for (int i = 1; i < (int)SWMP_MAX_PEERS; i++) CHECK(swmp_session_add_peer(&s, "Link") == i);
    CHECK(swmp_session_peer_count(&s) == SWMP_MAX_PEERS);
    CHECK(swmp_session_add_peer(&s, "Too many") == -1);
    CHECK(swmp_session_start(&s) && s.state == SWMP_SESSION_PLAYING);
    CHECK(!swmp_session_start(&s));

    SwmpPacketHeader h = peer_packet(&s, 3, 10);
    CHECK(swmp_session_accept(&s, &h) == SWMP_RECEIVE_ACCEPT);  // inspection does not consume it
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_ACCEPT);
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_DROP_STALE);
    h.sequence = 9;
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_DROP_STALE);
    h.sequence = 11;
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_ACCEPT);
    h.session_id++;
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_DROP_SESSION);
    h.session_id = s.session_id;
    h.sender_peer = s.local_peer;
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_DROP_PEER);
    CHECK(swmp_session_remove_peer(&s, 3));
    h.sender_peer = 3;
    CHECK(swmp_session_receive(&s, &h) == SWMP_RECEIVE_DROP_PEER);
    CHECK(swmp_session_add_peer(&s, "Late Link") == 3);

    uint32_t sequence = 0;
    CHECK(swmp_session_next_sequence(&s, SWMP_CHANNEL_EVENT, &sequence) && sequence == 1);
    CHECK(swmp_session_next_sequence(&s, SWMP_CHANNEL_EVENT, &sequence) && sequence == 2);
}

static void client_session_test(void) {
    SwmpSession s;
    swmp_session_init(&s);
    CHECK(swmp_session_join(&s, 0x8877, "Client"));
    CHECK(s.role == SWMP_ROLE_CLIENT && s.state == SWMP_SESSION_CONNECTING);
    CHECK(!swmp_session_client_welcome(&s, 0, "Host"));
    CHECK(swmp_session_client_welcome(&s, 2, "Host"));
    CHECK(s.local_peer == 2 && swmp_session_peer_count(&s) == 2);
    CHECK(swmp_session_add_remote_peer(&s, 5, "Remote Link"));
    CHECK(!swmp_session_add_remote_peer(&s, 5, "Duplicate"));
    CHECK(swmp_session_peer_count(&s) == 3);
    CHECK(swmp_session_remote_start(&s) && s.state == SWMP_SESSION_PLAYING);
    CHECK(swmp_session_remove_peer(&s, SWMP_HOST_PEER));
    CHECK(s.state == SWMP_SESSION_OFFLINE && s.role == SWMP_ROLE_NONE);
}

static const SwmpCompatibility local_build = {
    .protocol = SWMP_PROTOCOL_VERSION,
    .mod_version = {0, 1, 0},
    .game_version = {1, 9, 0},
    .savage_build = {0x71},
    .game_build = {0x92},
    .features = 7,
    .required_features = 1,
};

static void control_test(void) {
    uint8_t data[SWMP_CONTROL_MAX_SIZE + 1];
    size_t size = 0;
    SwmpControl in = {.hello.compatibility = local_build, .hello.name = "L\xc3\xadnk"};
    SwmpControl out = {0};
    in.hello.binding[15] = 0xa5;
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_HELLO, &in));
    CHECK(size == 96 && data[1] == SWMP_PROTOCOL_VERSION && data[14] == 0x71 && data[34] == 0x92 && data[89] == 0xa5);
    for (size_t n = 0; n < size; n++) CHECK(!swmp_control_decode(&out, SWMP_MSG_HELLO, data, n));
    CHECK(swmp_control_decode(&out, SWMP_MSG_HELLO, data, size));
    CHECK(!strcmp(in.hello.name, out.hello.name) && out.hello.compatibility.features == 7);
    CHECK(!swmp_control_decode(&out, SWMP_MSG_HELLO, data, size + 1));
    data[90] = 32;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_HELLO, data, size));
    data[90] = 5;
    data[91] = 0;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_HELLO, data, size));
    CHECK(!swmp_control_encode(data, size - 1, &size, SWMP_MSG_HELLO, &in));
    CHECK(swmp_player_name_valid("\xf0\x9f\x8e\xae"));
    CHECK(!swmp_player_name_valid("") && !swmp_player_name_valid("line\nbreak"));
    CHECK(!swmp_player_name_valid("\xc2\x9f") && !swmp_player_name_valid("\xe0\x80\xaf"));
    CHECK(!swmp_player_name_valid("\xed\xa0\x80") && !swmp_player_name_valid("\xf4\x90\x80\x80"));
    CHECK(!swmp_player_name_valid("\xe2\x82") && !swmp_player_name_valid("\x80"));

    in = (SwmpControl){.welcome.local_peer = 7, .welcome.playing = true, .welcome.features = 5};
    for (size_t i = 0; i < SWMP_MAX_PEERS; i++)
        memset(in.welcome.names[i], 'A' + (int)i, SWMP_PLAYER_NAME_SIZE - 1);
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_WELCOME, &in));
    CHECK(size == SWMP_CONTROL_MAX_SIZE);
    CHECK(swmp_control_decode(&out, SWMP_MSG_WELCOME, data, size));
    CHECK(out.welcome.local_peer == 7 && out.welcome.playing && out.welcome.features == 5);
    CHECK(!memcmp(out.welcome.names, in.welcome.names, sizeof in.welcome.names));
    data[6] = 1;  // duplicate ID and no host
    CHECK(!swmp_control_decode(&out, SWMP_MSG_WELCOME, data, size));
    data[6] = 0;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_WELCOME, data, size - 33));  // missing assigned peer

    in = (SwmpControl){.reject.code = SWMP_REJECT_FULL, .reject.text = "Lobby is full"};
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_REJECT, &in));
    CHECK(swmp_control_decode(&out, SWMP_MSG_REJECT, data, size) && out.reject.code == SWMP_REJECT_FULL);
    data[1] = SWMP_REJECT_TEXT_SIZE;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_REJECT, data, size));
    CHECK(swmp_control_encode(NULL, 0, &size, SWMP_MSG_START, NULL) && size == 0);
    CHECK(swmp_control_decode(&out, SWMP_MSG_START, NULL, 0));
    CHECK(!swmp_control_decode(&out, SWMP_MSG_START, data, 1));
    in = (SwmpControl){.peer.id = 4, .peer.name = "Remote"};
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_PEER_JOINED, &in));
    CHECK(swmp_control_decode(&out, SWMP_MSG_PEER_JOINED, data, size));
    CHECK(out.peer.id == 4 && !strcmp(out.peer.name, "Remote"));
    CHECK(!swmp_control_decode(&out, SWMP_MSG_PEER_LEFT, data, size));
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_PEER_LEFT, &in));
    CHECK(size == 1 && swmp_control_decode(&out, SWMP_MSG_PEER_LEFT, data, size) && out.peer.id == 4);
    data[0] = SWMP_HOST_PEER;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_PEER_LEFT, data, size));
    in = (SwmpControl){.pickup = {.request = 42, .model = SWMP_GEAR_ID(SHIELD, 1), .instance = 1,
        .owner = 0, .collector = 1, .result = SWMP_PICKUP_GRANTED, .durability = 750,
        .modifier_flags = UINT32_C(0x80000080), .modifier_value = 3}};
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_ITEM_PICKUP, &in));
    CHECK(swmp_control_decode(&out, SWMP_MSG_ITEM_PICKUP, data, size));
    CHECK(out.pickup.durability == 750 && out.pickup.modifier_flags == UINT32_C(0x80000080) &&
          out.pickup.modifier_value == 3);
    CHECK(!swmp_control_decode(&out, SWMP_MSG_ITEM_PICKUP, data, size - 1));
    data[17] = SWMP_PICKUP_REQUEST;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_ITEM_PICKUP, data, size));
    in.pickup.durability = SWMP_PICKUP_MAX_DURABILITY + 1;
    CHECK(!swmp_control_encode(data, sizeof data, &size, SWMP_MSG_ITEM_PICKUP, &in));

    in = (SwmpControl){.equipment = {.peer = 3, .state = {
        .gear = {.id = {SWMP_GEAR_ID(LSWORD, 32), SWMP_GEAR_ID(SHIELD, 1), SWMP_GEAR_ID(BOW, 1)},
                 .armor = {UINT32_C(0x10203040), UINT32_C(0x50607080), 0},
                 .armor_dye = {0, SWMP_ARMOR_DYE_MAX, 0}}, .revision = 8}}};
    CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_EQUIPMENT, &in));
    CHECK(swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size));
    CHECK(size == 26 && out.equipment.peer == 3 && out.equipment.state.revision == 8);
    CHECK(!memcmp(out.equipment.state.gear.id, in.equipment.state.gear.id, sizeof in.equipment.state.gear.id));
    CHECK(!memcmp(out.equipment.state.gear.armor, in.equipment.state.gear.armor, sizeof in.equipment.state.gear.armor));
    CHECK(!memcmp(out.equipment.state.gear.armor_dye, in.equipment.state.gear.armor_dye, SWMP_ARMOR_SLOTS));
    CHECK(data[5] == 0x07 && data[6] == 0xf0);
    CHECK(data[11] == 0x10 && data[18] == 0x80 && data[24] == SWMP_ARMOR_DYE_MAX);
    data[24] = SWMP_ARMOR_DYE_MAX + 1;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size));
    data[24] = SWMP_ARMOR_DYE_MAX;
    data[25] = 1;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size));
    data[25] = 0;
    in.equipment.state.gear.armor_dye[SWMP_ARMOR_LOWER] = 1;
    CHECK(!swmp_gear_set_valid(in.equipment.state.gear));
    in.equipment.state.gear.armor_dye[SWMP_ARMOR_LOWER] = 0;
    CHECK(!swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, 23));
    CHECK(!swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size - 1));
    memcpy(data + 9, data + 7, 2);
    CHECK(!swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size));

    in.equipment.state.gear.id[SWMP_GEAR_SHIELD] = SWMP_GEAR_ID(SHIELD, 30);
    in.equipment.state.gear.id[SWMP_GEAR_BOW] = SWMP_GEAR_ID(BOW, 72);
    const uint16_t weapons[] = {
        SWMP_GEAR_ID(SWORD, 503), SWMP_GEAR_ID(SPEAR, 80), SWMP_GEAR_ID(LSWORD, 74),
    };
    for (unsigned i = 0; i < sizeof weapons / sizeof *weapons; i++) {
        in.equipment.state.gear.id[SWMP_GEAR_WEAPON] = weapons[i];
        CHECK(swmp_control_encode(data, sizeof data, &size, SWMP_MSG_EQUIPMENT, &in));
        CHECK(swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size));
        CHECK(!memcmp(out.equipment.state.gear.id, in.equipment.state.gear.id, sizeof in.equipment.state.gear.id));
        memcpy(data + 7, data + 5, 2);
        CHECK(!swmp_control_decode(&out, SWMP_MSG_EQUIPMENT, data, size));
    }
    in.equipment.state.gear.id[SWMP_GEAR_WEAPON] = SWMP_GEAR_ID(SWORD, 0);
    CHECK(!swmp_control_encode(data, sizeof data, &size, SWMP_MSG_EQUIPMENT, &in));
    in.equipment.state.gear.id[SWMP_GEAR_WEAPON] = UINT16_MAX;
    CHECK(!swmp_control_encode(data, sizeof data, &size, SWMP_MSG_EQUIPMENT, &in));
}

static bool raw_control(SwmpTransport *t, SwmpConnection connection, SwmpMessageType type, uint8_t sender,
                        uint64_t session, uint32_t sequence, const SwmpControl *msg) {
    uint8_t packet[SWMP_PACKET_HEADER_SIZE + SWMP_CONTROL_MAX_SIZE];
    size_t size;
    if (!swmp_control_encode(packet + SWMP_PACKET_HEADER_SIZE, SWMP_CONTROL_MAX_SIZE, &size, type, msg))
        return false;
    SwmpPacketHeader h = {
        .version = SWMP_PROTOCOL_VERSION, .type = (uint8_t)type, .payload_size = (uint32_t)size,
        .session_id = session, .sender_peer = sender, .channel = SWMP_CHANNEL_CONTROL, .sequence = sequence,
    };
    size += SWMP_PACKET_HEADER_SIZE;
    return swmp_packet_encode(packet, size, &h) == SWMP_PACKET_OK &&
           t->send(t->context, connection, SWMP_CHANNEL_CONTROL, packet, size);
}

static unsigned host_joins, observer_joins, host_leaves, observer_leaves;
static unsigned pickups_received;
static SwmpPickup last_pickup;

static void record_pickup(const SwmpPickup *pickup) {
    last_pickup = *pickup;
    pickups_received++;
}
static char last_join[SWMP_PLAYER_NAME_SIZE];
static char last_host_leave[SWMP_PLAYER_NAME_SIZE], last_observer_leave[SWMP_PLAYER_NAME_SIZE];

static void host_peer_changed(const char *name, bool joined, uint64_t now) {
    (void)now;
    if (joined) {
        host_joins++;
        strcpy(last_join, name);
    } else {
        host_leaves++;
        strcpy(last_host_leave, name);
    }
}

static void observer_peer_changed(const char *name, bool joined, uint64_t now) {
    (void)now;
    CHECK(swmp_player_name_valid(name));
    if (joined) {
        observer_joins++;
    } else {
        observer_leaves++;
        strcpy(last_observer_leave, name);
    }
}

static void lobby_test(void) {
    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpLobby lobbies[SWMP_MAX_PEERS + 1];
    for (unsigned i = 0; i <= SWMP_MAX_PEERS; i++)
        swmp_lobby_init(&lobbies[i], swmp_mock_transport(mock, i));
    SwmpLobby *host = &lobbies[0], *extra = &lobbies[SWMP_MAX_PEERS];
    host->peer_changed = host_peer_changed;
    lobbies[2].peer_changed = observer_peer_changed;
    CHECK(swmp_lobby_host(host, &local_build, "Host", NULL, 0x9876));
    swmp_lobby_poll(host, 0);
    CHECK(host->invite[0]);
    SwmpCompatibility other = local_build;
    other.game_build[0]++;
    CHECK(swmp_lobby_join(extra, &other, "Extra", NULL, host->invite, 0));
    swmp_lobby_poll(extra, 0);
    swmp_lobby_poll(host, 0);
    swmp_lobby_poll(extra, 0);
    CHECK(!extra->joining && extra->rejection == SWMP_REJECT_BUILD);
    CHECK(swmp_session_peer_count(&host->session) == 1);
    CHECK(!swmp_session_remote_roster(&host->session).generation[1]);
    other = local_build;
    other.required_features = other.features = 8;
    CHECK(swmp_lobby_join(extra, &other, "Extra", NULL, host->invite, 0));
    swmp_lobby_poll(extra, 0);
    swmp_lobby_poll(host, 0);
    swmp_lobby_poll(extra, 0);
    CHECK(!extra->joining && extra->rejection == SWMP_REJECT_FEATURES);
    CHECK(!swmp_lobby_join(extra, &local_build, "Extra", NULL, "wrong invite", 0));
    for (unsigned i = 1; i <= SWMP_MAX_PEERS; i++) {
        char name[SWMP_PLAYER_NAME_SIZE];
        snprintf(name, sizeof name, "Link %u", i);
        other = local_build;
        other.features = 5;
        CHECK(swmp_lobby_join(&lobbies[i], &other, name, NULL, host->invite, 1));
        swmp_lobby_poll(&lobbies[i], 1);
    }
    swmp_lobby_poll(host, 1);
    for (unsigned i = 1; i < SWMP_MAX_PEERS; i++) {
        swmp_lobby_poll(&lobbies[i], 1);
        CHECK(lobbies[i].session.local_peer == i && lobbies[i].features == 5);
        CHECK(swmp_session_peer_count(&lobbies[i].session) == SWMP_MAX_PEERS);
        CHECK(!strcmp(lobbies[i].session.peers[7].name, "Link 7"));
    }
    swmp_lobby_poll(extra, 1);
    CHECK(extra->rejection == SWMP_REJECT_FULL);
    CHECK(host_joins == 7 && observer_joins == 5 && !strcmp(last_join, "Link 7"));
    SwmpGearSet with_bow = {.id = {SWMP_GEAR_ID(LSWORD, 32), SWMP_GEAR_ID(SHIELD, 1), SWMP_GEAR_ID(BOW, 1)}};
    SwmpGearSet with_spear = {.id = {SWMP_GEAR_ID(SPEAR, 1), SWMP_GEAR_ID(SHIELD, 1), SWMP_GEAR_ID(BOW, 1)}};
    SwmpGearSet without_bow = {.id = {SWMP_GEAR_ID(SPEAR, 1), SWMP_GEAR_ID(SHIELD, 1)}};
    SwmpGearSet axe = {.id = {SWMP_GEAR_ID(LSWORD, 32)}};
    swmp_lobby_set_equipment(&lobbies[1], with_bow);
    swmp_lobby_set_equipment(&lobbies[1], with_bow);
    swmp_lobby_set_equipment(&lobbies[3], axe);
    SwmpControl forged = {.equipment = {.peer = 3, .state = {.revision = 99}}};
    CHECK(raw_control(&lobbies[1].transport, lobbies[1].links[0].connection, SWMP_MSG_EQUIPMENT, 1,
                      host->session.session_id, 100, &forged));
    // Position updates work in an open lobby, without START, and the host relays every peer in a batch.
    SwmpPlayerSnapshot position = {.area_id = 1, .gear_pose = {
        [SWMP_GEAR_WEAPON].offset_mm = {250, 1420},
        [SWMP_GEAR_SHIELD].offset_mm = {0, 1300, -350},
        [SWMP_GEAR_BOW].offset_mm = {100, 1200, -400},
    }, .arrow_pose.offset_mm = {-280, 1280, 450}};
    for (uint8_t i = 1; i < SWMP_MAX_PEERS; i++) {
        position.flags = i == 1 ? SWMP_PLAYER_WEAPON_POSE | SWMP_PLAYER_SHIELD_POSE | SWMP_PLAYER_BOW_POSE :
            i == 3 ? SWMP_PLAYER_WEAPON_POSE : 0;
        position.nocked_arrow = i == 1 ? SWMP_ARROW_ANCIENT : SWMP_ARROW_NONE;
        position.bow_animation = i == 1 ? SWMP_BOW_ANIM_DRAW : SWMP_BOW_ANIM_NONE;
        // The sender discards animation states without the corresponding equipment pose.
        position.shield_animation = SWMP_SHIELD_ANIM_EQUIP_ON;
        position.sampled_ms = UINT32_MAX - i;
        position.animation_activation = i;
        position.animation_phase = 43;
        position.position_mm[0] = i * 1000;
        position.items[0] = i == 1 ? (SwmpItemPose){.model = SWMP_GEAR_ID(SWORD, 1), .instance = 19,
                                                 .collectible = true, .released = true}
                                  : (SwmpItemPose){0};
        swmp_lobby_send_position(&lobbies[i], &position, 1);
    }
    swmp_lobby_poll(host, 1);
    position.position_mm[0] = 10;
    position.sampled_ms = 42;
    position.animation_activation = position.animation_phase = 0;
    position.shield_animation = SWMP_SHIELD_ANIM_NONE;
    SwmpEnvironment environment = {.time_milli = 359999, .weather = 2, .forecast = {2, 3, 1, 0, 8}};
    uint8_t forecast_packet[SWMP_ENVIRONMENT_SIZE];
    SwmpEnvironment decoded_environment;
    CHECK(swmp_environment_encode(forecast_packet, &environment));
    forecast_packet[SWMP_ENVIRONMENT_SIZE - 1] = SWMP_WEATHER_TYPES;
    CHECK(!swmp_environment_decode(&decoded_environment, forecast_packet));
    swmp_lobby_send_state(host, &position, &environment, 1);
    swmp_lobby_poll(&lobbies[2], 1);
    CHECK(lobbies[2].environment.area_id == 1 && lobbies[2].environment.received_at == 1);
    CHECK(lobbies[2].environment.state.time_milli == 359999 && lobbies[2].environment.state.weather == 2);
    CHECK(!memcmp(lobbies[2].environment.state.forecast, environment.forecast, sizeof environment.forecast));
    CHECK(lobbies[2].equipment[1].revision == 1 && lobbies[2].equipment[3].revision == 1);
    CHECK(lobbies[2].equipment[3].gear.id[SWMP_GEAR_WEAPON] == SWMP_GEAR_ID(LSWORD, 32));
    CHECK(lobbies[2].positions[1].snapshot.equipment_revision == lobbies[2].equipment[1].revision);
    CHECK(lobbies[2].positions[1].snapshot.gear_pose[SWMP_GEAR_WEAPON].offset_mm[1] == 1420);
    CHECK(lobbies[2].positions[1].snapshot.gear_pose[SWMP_GEAR_SHIELD].offset_mm[2] == -350);
    CHECK(lobbies[2].positions[1].snapshot.gear_pose[SWMP_GEAR_BOW].offset_mm[2] == -400);
    CHECK(lobbies[2].positions[1].snapshot.nocked_arrow == SWMP_ARROW_ANCIENT);
    CHECK(lobbies[2].positions[1].snapshot.bow_animation == SWMP_BOW_ANIM_DRAW);
    CHECK(lobbies[2].positions[1].snapshot.shield_animation == SWMP_SHIELD_ANIM_EQUIP_ON);
    CHECK(lobbies[2].positions[3].snapshot.shield_animation == SWMP_SHIELD_ANIM_NONE);
    CHECK(lobbies[2].positions[1].snapshot.arrow_pose.offset_mm[2] == 450);
    CHECK(lobbies[2].positions[3].snapshot.nocked_arrow == SWMP_ARROW_NONE);
    for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++) {
        if (i == 2) continue;
        CHECK(swmp_position_fresh(&lobbies[2].positions[i], 1));
        CHECK(lobbies[2].positions[i].snapshot.position_mm[0] == (i ? i * 1000 : 10));
        CHECK(lobbies[2].positions[i].snapshot.sampled_ms == (i ? UINT32_MAX - i : 42));
        CHECK(lobbies[2].positions[i].snapshot.animation_activation == i);
        CHECK(lobbies[2].positions[i].snapshot.animation_phase == (i ? 43 : 0));
    }
    lobbies[1].pickup_received = lobbies[2].pickup_received = record_pickup;
    SwmpPickup pickup = {.request = 37, .model = SWMP_GEAR_ID(SWORD, 1), .instance = 19, .owner = 1, .collector = 2};
    CHECK(swmp_lobby_send_pickup(&lobbies[3], &pickup, 1));
    swmp_lobby_poll(host, 1);
    swmp_lobby_poll(&lobbies[1], 1);
    CHECK(pickups_received == 0);
    CHECK(swmp_lobby_send_pickup(&lobbies[2], &pickup, 1));
    swmp_lobby_poll(host, 1);
    swmp_lobby_poll(&lobbies[1], 1);
    CHECK(pickups_received == 1 && last_pickup.result == SWMP_PICKUP_REQUEST && last_pickup.request == 37);
    pickup.result = SWMP_PICKUP_GRANTED;
    pickup.durability = 1934;
    CHECK(swmp_lobby_send_pickup(&lobbies[1], &pickup, 1));
    swmp_lobby_poll(host, 1);
    swmp_lobby_poll(&lobbies[2], 1);
    CHECK(pickups_received == 2 && last_pickup.result == SWMP_PICKUP_GRANTED && last_pickup.request == 37 &&
          last_pickup.durability == 1934);
    pickup.result = SWMP_PICKUP_REQUEST;
    pickup.durability = 0;
    pickup.request++;
    host->positions[1].snapshot.items[0].collectible = false;
    CHECK(swmp_lobby_send_pickup(&lobbies[2], &pickup, 1));
    swmp_lobby_poll(host, 1);
    swmp_lobby_poll(&lobbies[1], 1);
    swmp_lobby_poll(&lobbies[2], 1);
    CHECK(pickups_received == 3 && last_pickup.result == SWMP_PICKUP_DENIED && last_pickup.request == 38);
    CHECK(swmp_lobby_start(host));
    uint32_t old_epoch = host->roster_epoch;

    SwmpRemoteRoster host_before = swmp_session_remote_roster(&host->session);
    SwmpRemoteRoster client_before = swmp_session_remote_roster(&lobbies[2].session);
    CHECK(!host_before.generation[0] && host_before.generation[3]);
    CHECK(client_before.generation[0] && !client_before.generation[2] && client_before.generation[3]);
    swmp_lobby_leave(&lobbies[3]);
    swmp_lobby_poll(host, 2);
    CHECK(!swmp_session_remote_roster(&host->session).generation[3]);

    // Reuse the same slot and display name before the observer polls either roster event.
    CHECK(swmp_lobby_join(extra, &local_build, "Link 3", NULL, host->invite, 2));
    CHECK(!swmp_session_remote_roster(&extra->session).generation[0]);
    swmp_lobby_poll(extra, 2);
    swmp_lobby_poll(host, 2);
    swmp_lobby_poll(extra, 2);
    CHECK(extra->session.state == SWMP_SESSION_PLAYING && extra->session.local_peer == 3);
    CHECK(swmp_session_peer_count(&extra->session) == SWMP_MAX_PEERS);
    SwmpRemoteRoster late = swmp_session_remote_roster(&extra->session);
    for (uint8_t i = 0; i < SWMP_MAX_PEERS; i++) CHECK((late.generation[i] != 0) == (i != 3));
    swmp_lobby_poll(&lobbies[2], 2);
    CHECK(lobbies[2].session.state == SWMP_SESSION_PLAYING);
    CHECK(!strcmp(lobbies[2].session.peers[3].name, "Link 3"));
    CHECK(host_joins == 8 && observer_joins == 6 && !strcmp(last_join, "Link 3"));
    CHECK(host_leaves == 1 && observer_leaves == 1);
    CHECK(!strcmp(last_host_leave, "Link 3") && !strcmp(last_observer_leave, "Link 3"));
    SwmpRemoteRoster host_after = swmp_session_remote_roster(&host->session);
    SwmpRemoteRoster client_after = swmp_session_remote_roster(&lobbies[2].session);
    CHECK(host_after.generation[3] > host_before.generation[3]);
    CHECK(client_after.generation[3] > client_before.generation[3]);
    CHECK(host_after.generation[1] == host_before.generation[1]);
    CHECK(client_after.generation[0] == client_before.generation[0]);
    CHECK(!host->positions[3].snapshot.area_id && !lobbies[2].positions[3].snapshot.area_id);
    CHECK(!host->equipment[3].revision && !lobbies[2].equipment[3].revision && !extra->equipment[3].revision);
    CHECK(extra->equipment[1].revision == 1 && extra->equipment[1].gear.id[SWMP_GEAR_BOW] == SWMP_GEAR_ID(BOW, 1));
    swmp_lobby_set_equipment(&lobbies[1], with_spear);
    swmp_lobby_poll(host, 2);
    swmp_lobby_poll(extra, 2);
    CHECK(extra->equipment[1].revision == 2);
    CHECK(extra->equipment[1].gear.id[SWMP_GEAR_WEAPON] == SWMP_GEAR_ID(SPEAR, 1));
    CHECK(extra->equipment[1].gear.id[SWMP_GEAR_SHIELD] == SWMP_GEAR_ID(SHIELD, 1));
    CHECK(extra->equipment[1].gear.id[SWMP_GEAR_BOW] == SWMP_GEAR_ID(BOW, 1));
    swmp_lobby_set_equipment(&lobbies[1], without_bow);
    swmp_lobby_poll(host, 2);
    swmp_lobby_poll(extra, 2);
    CHECK(extra->equipment[1].revision == 3 && extra->equipment[1].gear.id[SWMP_GEAR_BOW] == SWMP_GEAR_NONE);
    CHECK(extra->equipment[1].gear.id[SWMP_GEAR_SHIELD] == SWMP_GEAR_ID(SHIELD, 1));
    CHECK(extra->equipment[1].gear.id[SWMP_GEAR_WEAPON] == SWMP_GEAR_ID(SPEAR, 1));

    // A host state datagram from before the replacement cannot populate the reused slot.
    uint8_t packet[SWMP_PACKET_HEADER_SIZE + 1 + SWMP_ENVIRONMENT_SIZE + 2 * SWMP_PLAYER_SNAPSHOT_SIZE];
    SwmpPacketHeader state = {
        .version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_PLAYER_SNAPSHOT,
        .payload_size = 1 + SWMP_ENVIRONMENT_SIZE + 2 * SWMP_PLAYER_SNAPSHOT_SIZE, .session_id = host->session.session_id,
        .sender_peer = SWMP_HOST_PEER, .channel = SWMP_CHANNEL_STATE, .sequence = 2, .tick = old_epoch,
    };
    position.peer_id = SWMP_HOST_PEER;
    environment.weather = 6;
    packet[SWMP_PACKET_HEADER_SIZE] = 1;
    CHECK(swmp_environment_encode(packet + SWMP_PACKET_HEADER_SIZE + 1, &environment));
    CHECK(swmp_player_snapshot_encode(packet + SWMP_PACKET_HEADER_SIZE + 1 + SWMP_ENVIRONMENT_SIZE,
                                      SWMP_PLAYER_SNAPSHOT_SIZE, &position));
    position.peer_id = 3;
    CHECK(swmp_player_snapshot_encode(packet + SWMP_PACKET_HEADER_SIZE + 1 + SWMP_ENVIRONMENT_SIZE +
                                      SWMP_PLAYER_SNAPSHOT_SIZE, SWMP_PLAYER_SNAPSHOT_SIZE, &position));
    CHECK(swmp_packet_encode(packet, sizeof packet, &state) == SWMP_PACKET_OK);
    CHECK(host->transport.send(host->transport.context, lobbies[2].links[0].connection,
                              SWMP_CHANNEL_STATE, packet, sizeof packet));
    swmp_lobby_poll(&lobbies[2], 2);
    CHECK(!lobbies[2].positions[3].snapshot.area_id);
    CHECK(lobbies[2].environment.state.weather == 2);

    // A client cannot supply an environment even with an authenticated sender and valid payload.
    state.sender_peer = 3;
    state.tick = 0;
    state.payload_size -= SWMP_PLAYER_SNAPSHOT_SIZE;
    CHECK(swmp_player_snapshot_encode(packet + SWMP_PACKET_HEADER_SIZE + 1 + SWMP_ENVIRONMENT_SIZE,
                                      SWMP_PLAYER_SNAPSHOT_SIZE, &position));
    CHECK(swmp_packet_encode(packet, sizeof packet, &state) == SWMP_PACKET_OK);
    CHECK(extra->transport.send(extra->transport.context, extra->links[0].connection,
                                SWMP_CHANNEL_STATE, packet, SWMP_PACKET_HEADER_SIZE + state.payload_size));
    swmp_lobby_poll(host, 2);
    CHECK(!host->environment.area_id && !host->positions[3].snapshot.area_id);

    // A late join sees current players with the next batch, and expired entries drop out.
    SwmpPlayerSnapshot before_unequip = position;
    before_unequip.flags = SWMP_PLAYER_BOW_POSE;
    before_unequip.nocked_arrow = SWMP_ARROW_NORMAL;
    before_unequip.bow_animation = SWMP_BOW_ANIM_DRAW;
    before_unequip.ragdoll = true;
    before_unequip.bones[SWMP_RAGDOLL_BONES - 1].matrix[10] = -375;
    swmp_lobby_send_position(&lobbies[1], &before_unequip, 51);
    swmp_lobby_poll(host, 51);
    environment.time_milli = 0;
    swmp_lobby_send_state(host, &position, &environment, 51);
    swmp_lobby_poll(extra, 51);
    CHECK(extra->environment.area_id == 1 && extra->environment.state.time_milli == 0);
    CHECK(extra->environment.state.weather == 6);
    const SwmpPlayerSnapshot *after_unequip = &extra->positions[1].snapshot;
    CHECK(after_unequip->equipment_revision == 3 && !(after_unequip->flags & SWMP_PLAYER_BOW_POSE));
    CHECK(after_unequip->nocked_arrow == SWMP_ARROW_NONE && after_unequip->bow_animation == SWMP_BOW_ANIM_NONE);
    CHECK(after_unequip->ragdoll && after_unequip->bones[SWMP_RAGDOLL_BONES - 1].matrix[10] == -375);
    CHECK(extra->positions[2].snapshot.position_mm[0] == 2000);
    CHECK(!swmp_position_fresh(&extra->positions[2], 1051));
    swmp_lobby_send_position(host, &position, 1051);
    swmp_lobby_poll(extra, 1051);
    CHECK(!extra->positions[2].snapshot.area_id);
    CHECK(!extra->environment.area_id);

    // A client snapshot can be lost or delayed. A newer action must survive both cases.
    position.area_id = 2;
    position.action = 1;
    swmp_mock_fault(mock, SWMP_MAX_PEERS, SWMP_MOCK_DROP_STATE);
    swmp_lobby_send_position(extra, &position, 1101);
    swmp_lobby_poll(host, 1101);
    CHECK(!host->positions[3].snapshot.area_id);
    swmp_lobby_send_position(extra, &position, 1151);
    position.area_id = 3;
    position.action = 2;
    position.health_q4 = 9;
    position.rotation[1] = -16384;
    position.position_mm[0] = -24000;
    swmp_mock_fault(mock, SWMP_MAX_PEERS, SWMP_MOCK_REORDER_STATE);
    swmp_lobby_send_position(extra, &position, 1201);
    swmp_lobby_poll(host, 1201);
    CHECK(host->positions[3].snapshot.action == 2);
    swmp_lobby_send_position(host, &position, 1201);
    swmp_lobby_poll(&lobbies[2], 1201);
    const SwmpPlayerSnapshot *latest = &lobbies[2].positions[3].snapshot;
    CHECK(latest->area_id == 3 && latest->action == 2 && latest->health_q4 == 9);
    CHECK(latest->rotation[1] == -16384 && latest->position_mm[0] == -24000);

    // A lost withdrawal must expire even if the host continues batching other players.
    position.area_id = 0;
    swmp_mock_fault(mock, SWMP_MAX_PEERS, SWMP_MOCK_DROP_STATE);
    swmp_lobby_send_position(extra, &position, 1251);
    swmp_lobby_poll(host, 1251);
    position.area_id = 1;
    swmp_lobby_send_position(host, &position, 2251);
    swmp_lobby_poll(&lobbies[2], 2251);
    CHECK(!lobbies[2].positions[3].snapshot.area_id);
    CHECK(lobbies[2].positions[SWMP_HOST_PEER].snapshot.area_id == 1);

    // An armor-only update advances the revision and keeps the rigid equipment intact.
    SwmpGearSet armored = without_bow;
    armored.armor[SWMP_ARMOR_HEAD] = UINT32_C(0x12345678);
    swmp_lobby_set_equipment(&lobbies[1], armored);
    swmp_lobby_poll(host, 2251);
    swmp_lobby_poll(extra, 2251);
    CHECK(extra->equipment[1].revision == 4);
    CHECK(extra->equipment[1].gear.armor[SWMP_ARMOR_HEAD] == armored.armor[SWMP_ARMOR_HEAD]);
    CHECK(!memcmp(extra->equipment[1].gear.id, without_bow.id, sizeof without_bow.id));

    armored.armor_dye[SWMP_ARMOR_HEAD] = 2;
    swmp_lobby_set_equipment(&lobbies[1], armored);
    swmp_lobby_poll(host, 2251);
    swmp_lobby_poll(extra, 2251);
    CHECK(extra->equipment[1].revision == 5);
    CHECK(extra->equipment[1].gear.armor_dye[SWMP_ARMOR_HEAD] == 2);
    CHECK(extra->equipment[1].gear.armor[SWMP_ARMOR_HEAD] == armored.armor[SWMP_ARMOR_HEAD]);
    CHECK(!memcmp(extra->equipment[1].gear.id, without_bow.id, sizeof without_bow.id));

    swmp_lobby_leave(host);
    for (unsigned i = 1; i <= SWMP_MAX_PEERS; i++) {
        swmp_lobby_poll(&lobbies[i], 2252);
        CHECK(!lobbies[i].joining && lobbies[i].session.state == SWMP_SESSION_OFFLINE);
        SwmpRemoteRoster offline = swmp_session_remote_roster(&lobbies[i].session);
        for (uint8_t j = 0; j < SWMP_MAX_PEERS; j++) CHECK(!offline.generation[j]);
    }
    CHECK(host_leaves == 1 && observer_leaves == 2 && !strcmp(last_observer_leave, "Host"));
    swmp_mock_destroy(mock);
}

static void lobby_edge_test(void) {
    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpLobby host, client;
    swmp_lobby_init(&host, swmp_mock_transport(mock, 0));
    swmp_lobby_init(&client, swmp_mock_transport(mock, 1));
    CHECK(swmp_lobby_host(&host, &local_build, "Host", NULL, 42));
    swmp_lobby_poll(&host, 0);
    CHECK(swmp_lobby_join(&client, &local_build, "Client", NULL, host.invite, 0));
    swmp_lobby_poll(&client, SWMP_LOBBY_TIMEOUT_MS);
    CHECK(!client.joining && strstr(client.error, "timed out"));
    CHECK(swmp_lobby_join(&client, &local_build, "Client", NULL, host.invite, SWMP_LOBBY_TIMEOUT_MS));
    swmp_lobby_leave(&client);
    swmp_lobby_poll(&host, SWMP_LOBBY_TIMEOUT_MS);
    CHECK(swmp_session_peer_count(&host.session) == 1);

    SwmpTransport raw = swmp_mock_transport(mock, 2);
    SwmpTransportEvent event = {0};
    CHECK(raw.start_join(raw.context, NULL, host.invite, NULL, 0));
    CHECK(raw.poll(raw.context, &event) && event.type == SWMP_TRANSPORT_PEER_CONNECTED);
    SwmpConnection expired = event.connection;
    swmp_lobby_poll(&host, 6000);
    swmp_lobby_poll(&host, 6000 + SWMP_LOBBY_TIMEOUT_MS);
    CHECK(raw.poll(raw.context, &event) && event.type == SWMP_TRANSPORT_PEER_DISCONNECTED);
    raw.stop(raw.context);

    CHECK(raw.start_join(raw.context, NULL, host.invite, NULL, 0));
    CHECK(raw.poll(raw.context, &event) && event.type == SWMP_TRANSPORT_PEER_CONNECTED);
    SwmpConnection connection = event.connection;
    CHECK(connection != expired);
    SwmpControl hello = {.hello.compatibility = local_build, .hello.name = "Raw Link"};
    memcpy(hello.hello.binding, event.binding, SWMP_BINDING_SIZE);
    CHECK(raw_control(&raw, connection, SWMP_MSG_HELLO, 1, 0, 0, &hello));  // spoof before assignment
    swmp_lobby_poll(&host, 12000);
    CHECK(swmp_session_peer_count(&host.session) == 1 && !raw.poll(raw.context, &event));
    CHECK(raw_control(&raw, connection, SWMP_MSG_HELLO, SWMP_UNASSIGNED_PEER, 0, 0, &hello));
    CHECK(raw_control(&raw, connection, SWMP_MSG_HELLO, SWMP_UNASSIGNED_PEER, 0, 0, &hello));  // replay
    swmp_lobby_poll(&host, 12000);
    CHECK(swmp_session_peer_count(&host.session) == 2);
    SwmpPacketHeader h;
    CHECK(raw.poll(raw.context, &event) && swmp_packet_decode(&h, event.data, event.size) == SWMP_PACKET_OK &&
          h.type == SWMP_MSG_WELCOME);
    CHECK(!raw.poll(raw.context, &event));

    CHECK(swmp_lobby_join(&client, &local_build, "Client", NULL, host.invite, 12000));
    swmp_lobby_poll(&client, 12000);
    swmp_lobby_poll(&host, 12000);
    swmp_lobby_poll(&client, 12000);
    CHECK(client.session.local_peer == 2);
    CHECK(raw.poll(raw.context, &event) && swmp_packet_decode(&h, event.data, event.size) == SWMP_PACKET_OK &&
          h.type == SWMP_MSG_PEER_JOINED);

    SwmpControl ping = {.ping_token = UINT64_C(0x8765432112345678)};
    SwmpControl left = {.peer.id = 2};
    CHECK(raw_control(&raw, connection, SWMP_MSG_PING, 2, 42, 1, &ping));  // spoof a different live client
    CHECK(raw_control(&raw, connection, SWMP_MSG_PEER_LEFT, 1, 42, 1, &left));  // impersonate host authority
    CHECK(raw_control(&raw, connection, SWMP_MSG_PING, 1, 43, 1, &ping));  // wrong session
    swmp_lobby_poll(&host, 12000);
    CHECK(!raw.poll(raw.context, &event) && swmp_session_peer(&host.session, 2));
    CHECK(raw_control(&raw, connection, SWMP_MSG_PING, 1, 42, 1, &ping));
    CHECK(raw_control(&raw, connection, SWMP_MSG_PING, 1, 42, 1, &ping));
    swmp_lobby_poll(&host, 12000);
    SwmpControl pong;
    CHECK(raw.poll(raw.context, &event) && swmp_packet_decode(&h, event.data, event.size) == SWMP_PACKET_OK &&
          h.type == SWMP_MSG_PONG &&
          swmp_control_decode(&pong, SWMP_MSG_PONG, event.data + SWMP_PACKET_HEADER_SIZE, h.payload_size) &&
          pong.ping_token == ping.ping_token);
    CHECK(!raw.poll(raw.context, &event));
    raw.stop(raw.context);
    swmp_lobby_leave(&client);
    swmp_lobby_poll(&host, 12001);

    CHECK(raw.start_join(raw.context, NULL, host.invite, NULL, 0));
    CHECK(raw.poll(raw.context, &event) && event.type == SWMP_TRANSPORT_PEER_CONNECTED);
    // The old HELLO payload carries the previous connection binding.
    CHECK(raw_control(&raw, event.connection, SWMP_MSG_HELLO, SWMP_UNASSIGNED_PEER, 0, 0, &hello));
    swmp_lobby_poll(&host, 12001);
    CHECK(raw.poll(raw.context, &event) && swmp_packet_decode(&h, event.data, event.size) == SWMP_PACKET_OK &&
          h.type == SWMP_MSG_REJECT &&
          swmp_control_decode(&pong, SWMP_MSG_REJECT, event.data + SWMP_PACKET_HEADER_SIZE, h.payload_size) &&
          pong.reject.code == SWMP_REJECT_INVALID);
    CHECK(swmp_session_peer_count(&host.session) == 1);
    swmp_mock_destroy(mock);
}

static void lobby_backpressure_test(void) {
    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpLobby host, client;
    swmp_lobby_init(&host, swmp_mock_transport(mock, 0));
    SwmpTransport t = swmp_mock_transport(mock, 1);
    swmp_lobby_init(&client, t);
    CHECK(swmp_lobby_host(&host, &local_build, "Host", NULL, 95));
    swmp_lobby_poll(&host, 0);

    SwmpTransportEvent event = {0};
    CHECK(t.start_join(t.context, NULL, host.invite, NULL, 0));
    CHECK(t.poll(t.context, &event) && event.type == SWMP_TRANSPORT_PEER_CONNECTED);
    SwmpConnection id = event.connection;
    const uint8_t byte = 1;
    for (unsigned i = 0; i < SWMP_MOCK_QUEUE_SIZE; i++)
        CHECK(host.transport.send(host.transport.context, id, SWMP_CHANNEL_CONTROL, &byte, 1));
    SwmpControl hello = {.hello.compatibility = local_build, .hello.name = "Client"};
    memcpy(hello.hello.binding, event.binding, SWMP_BINDING_SIZE);
    CHECK(raw_control(&t, id, SWMP_MSG_HELLO, SWMP_UNASSIGNED_PEER, 0, 0, &hello));
    swmp_lobby_poll(&host, 1);
    CHECK(swmp_session_peer_count(&host.session) == 1);  // WELCOME could not be queued
    CHECK(t.poll(t.context, &event) && event.type == SWMP_TRANSPORT_PEER_DISCONNECTED);
    t.stop(t.context);

    CHECK(swmp_lobby_join(&client, &local_build, "Client", NULL, host.invite, 2));
    swmp_lobby_poll(&client, 2);
    swmp_lobby_poll(&host, 2);
    swmp_lobby_poll(&client, 2);
    CHECK(client.session.state == SWMP_SESSION_LOBBY && client.session.local_peer == 1);
    id = client.links[0].connection;
    for (unsigned i = 0; i < SWMP_MOCK_QUEUE_SIZE; i++)
        CHECK(host.transport.send(host.transport.context, id, SWMP_CHANNEL_CONTROL, &byte, 1));
    CHECK(swmp_lobby_start(&host));
    swmp_lobby_poll(&host, 3);
    swmp_lobby_poll(&client, 3);
    CHECK(host.session.state == SWMP_SESSION_PLAYING && swmp_session_peer_count(&host.session) == 1);
    CHECK(client.session.state == SWMP_SESSION_OFFLINE);
    swmp_mock_destroy(mock);
}

static void mock_test(void) {
    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpTransport host = swmp_mock_transport(mock, 0);
    SwmpTransport client = swmp_mock_transport(mock, 1);
    SwmpTransportEvent event = {0};
    CHECK(host.start_host(host.context, NULL, NULL, 0));
    CHECK(host.poll(host.context, &event) && event.type == SWMP_TRANSPORT_INVITE_READY);
    CHECK(client.start_join(client.context, NULL, event.text, NULL, 0));
    CHECK(host.poll(host.context, &event) && event.type == SWMP_TRANSPORT_PEER_CONNECTED);
    SwmpConnection id = event.connection;
    CHECK(client.poll(client.context, &event) && event.type == SWMP_TRANSPORT_PEER_CONNECTED);
    uint8_t byte = 1;
    swmp_mock_fault(mock, 0, SWMP_MOCK_DROP_STATE);
    CHECK(host.send(host.context, id, SWMP_CHANNEL_STATE, &byte, 1));
    CHECK(!client.poll(client.context, &event));
    CHECK(host.send(host.context, id, SWMP_CHANNEL_STATE, &byte, 1));
    byte = 2;
    swmp_mock_fault(mock, 0, SWMP_MOCK_REORDER_STATE);
    CHECK(host.send(host.context, id, SWMP_CHANNEL_STATE, &byte, 1));
    byte = 3;
    swmp_mock_fault(mock, 0, SWMP_MOCK_DUPLICATE_STATE);
    CHECK(host.send(host.context, id, SWMP_CHANNEL_STATE, &byte, 1));
    const uint8_t expected[] = {2, 1, 3, 3};
    for (size_t i = 0; i < sizeof expected; i++)
        CHECK(client.poll(client.context, &event) && event.type == SWMP_TRANSPORT_PACKET && event.size == 1 &&
              event.data[0] == expected[i]);
    CHECK(!client.poll(client.context, &event));

    for (unsigned i = 0; i < SWMP_MOCK_QUEUE_SIZE; i++)
        CHECK(host.send(host.context, id, SWMP_CHANNEL_STATE, &byte, 1));
    for (unsigned i = 0; i < SWMP_MOCK_QUEUE_SIZE; i++) {
        byte = (uint8_t)i;
        CHECK(host.send(host.context, id, SWMP_CHANNEL_CONTROL, &byte, 1));  // evicts queued state
    }
    CHECK(!host.send(host.context, id, SWMP_CHANNEL_CONTROL, &byte, 1));
    for (unsigned i = 0; i < SWMP_MOCK_QUEUE_SIZE; i++)
        CHECK(client.poll(client.context, &event) && event.type == SWMP_TRANSPORT_PACKET &&
              event.channel == SWMP_CHANNEL_CONTROL && event.size == 1 && event.data[0] == i);
    CHECK(!client.poll(client.context, &event));

    CHECK(host.send(host.context, id, SWMP_CHANNEL_CONTROL, &byte, 1));
    host.disconnect(host.context, id);
    CHECK(client.poll(client.context, &event) && event.type == SWMP_TRANSPORT_PEER_DISCONNECTED);
    CHECK(host.poll(host.context, &event) && event.type == SWMP_TRANSPORT_PEER_DISCONNECTED);
    CHECK(!client.poll(client.context, &event) && !host.send(host.context, id, SWMP_CHANNEL_STATE, &byte, 1));
    swmp_mock_destroy(mock);
}


static SwmpEnemyHit enemy_hits[SWMP_MAX_PEERS][4];
static unsigned enemy_hit_counts[SWMP_MAX_PEERS];
#define ENEMY_HIT_CALLBACK(n) \
    static void enemy_hit_##n(const SwmpEnemyHit *hit) { \
        if (enemy_hit_counts[n] < 4) enemy_hits[n][enemy_hit_counts[n]] = *hit; \
        enemy_hit_counts[n]++; \
    }
ENEMY_HIT_CALLBACK(0)
ENEMY_HIT_CALLBACK(1)
ENEMY_HIT_CALLBACK(2)

static void enemy_test(void) {
    SwmpEnemyTable in = {.area_id = 7, .blood_moon_milli = 2520500, .blood_moons = 3, .count = 2};
    in.enemies[0] = (SwmpEnemyState){.id = 1, .family = 0x80001234u, .position_mm = {-1041600, 250200, 1812100},
                                     .placement = 0x1eddc71cu, .yaw = -12000, .health = 72};
    in.enemies[1] = (SwmpEnemyState){.id = 9, .family = 0x80004321u, .position_mm = {1, -2, 3},
                                     .flags = SWMP_ENEMY_DEAD};
    uint8_t data[SWMP_ENEMY_TABLE_MAX_SIZE];
    size_t size = swmp_enemy_table_encode(data, sizeof data, &in);
    CHECK(size == SWMP_ENEMY_TABLE_HEADER_SIZE + 2 * SWMP_ENEMY_STATE_SIZE);
    SwmpEnemyTable out;
    CHECK(swmp_enemy_table_decode(&out, data, size));
    CHECK(out.blood_moon_milli == 2520500 && out.blood_moons == 3);
    CHECK(out.area_id == 7 && out.count == 2 && out.enemies[0].id == 1 && out.enemies[0].family == 0x80001234u);
    CHECK(out.enemies[0].position_mm[0] == -1041600 && out.enemies[0].position_mm[2] == 1812100);
    CHECK(out.enemies[0].yaw == -12000 && out.enemies[0].health == 72 && !out.enemies[0].flags);
    CHECK(out.enemies[1].flags == SWMP_ENEMY_DEAD && out.enemies[1].position_mm[1] == -2);
    CHECK(out.enemies[0].placement == 0x1eddc71cu && !out.enemies[1].placement);
    CHECK(!swmp_enemy_table_decode(&out, data, size - 1));
    const unsigned second = SWMP_ENEMY_TABLE_HEADER_SIZE + SWMP_ENEMY_STATE_SIZE;
    data[second + 22] = 0x80;  // an unknown flag
    CHECK(!swmp_enemy_table_decode(&out, data, size));
    data[second + 22] = SWMP_ENEMY_DEAD;
    data[second + 1] = 1;  // a repeated ID
    data[second] = 0;
    CHECK(!swmp_enemy_table_decode(&out, data, size));
    data[second + 23] = 2;  // the same ID from another owner
    CHECK(swmp_enemy_table_decode(&out, data, size) && out.enemies[1].owner == 2 && out.enemies[1].id == 1);
    data[second + 23] = SWMP_MAX_PEERS;  // no such peer
    CHECK(!swmp_enemy_table_decode(&out, data, size));
    in.enemies[1].id = 1;
    CHECK(!swmp_enemy_table_encode(data, sizeof data, &in));
    in.enemies[1].owner = 3;
    CHECK(swmp_enemy_table_encode(data, sizeof data, &in));
    in.enemies[1].owner = 0;
    in.enemies[1].id = 0;
    CHECK(!swmp_enemy_table_encode(data, sizeof data, &in));
    in.enemies[1].id = 9;
    in.count = SWMP_ENEMY_SLOTS + 1;
    CHECK(!swmp_enemy_table_encode(data, sizeof data, &in));
    in.count = 2;
    CHECK(!swmp_enemy_table_encode(data, size - 1, &in));

    // The sender's killed placements follow the enemies.
    in.killed_count = SWMP_ENEMY_KILLED_SLOTS;
    for (unsigned i = 0; i < SWMP_ENEMY_KILLED_SLOTS; i++) in.killed[i] = 0x85788b73u + i;
    size = swmp_enemy_table_encode(data, sizeof data, &in);
    CHECK(size == SWMP_ENEMY_TABLE_HEADER_SIZE + 2 * SWMP_ENEMY_STATE_SIZE + SWMP_ENEMY_KILLED_SLOTS * 4);
    CHECK(swmp_enemy_table_decode(&out, data, size) && out.killed_count == SWMP_ENEMY_KILLED_SLOTS);
    CHECK(out.killed[0] == 0x85788b73u && out.killed[SWMP_ENEMY_KILLED_SLOTS - 1] == 0x85788b73u + 15);
    CHECK(!swmp_enemy_table_decode(&out, data, size - 4));
    memset(data + size - 4, 0, 4);  // an empty placement
    CHECK(!swmp_enemy_table_decode(&out, data, size));
    in.killed[3] = 0;
    CHECK(!swmp_enemy_table_encode(data, sizeof data, &in));
    in.killed_count = SWMP_ENEMY_KILLED_SLOTS + 1;
    CHECK(!swmp_enemy_table_encode(data, sizeof data, &in));
    in.killed_count = 0;

    SwmpControl hit = {.enemy_hit = {.family = 0x80001234u, .id = 1, .damage = 5,
                                     .reaction = SWMP_ENEMY_REACTION_BLOWN, .attacker = 2, .owner = 1,
                                     .position_mm = {-1030500, 120250, 1814000}}};
    uint8_t control[SWMP_CONTROL_MAX_SIZE];
    SwmpControl back;
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    CHECK(size == SWMP_ENEMY_HIT_SIZE);
    CHECK(swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
    CHECK(back.enemy_hit.family == 0x80001234u && back.enemy_hit.id == 1 && back.enemy_hit.damage == 5);
    CHECK(back.enemy_hit.reaction == SWMP_ENEMY_REACTION_BLOWN && back.enemy_hit.attacker == 2 &&
          back.enemy_hit.owner == 1);
    CHECK(back.enemy_hit.position_mm[0] == -1030500 && back.enemy_hit.position_mm[1] == 120250 &&
          back.enemy_hit.position_mm[2] == 1814000);
    control[10] = SWMP_MAX_PEERS;  // no such owner
    CHECK(!swmp_control_decode(&back, SWMP_MSG_DAMAGE_REQUEST, control, size));
    control[10] = 1;
    control[8] = SWMP_ENEMY_REACTION_COUNT;
    CHECK(!swmp_control_decode(&back, SWMP_MSG_DAMAGE_REQUEST, control, size));
    CHECK(!swmp_control_decode(&back, SWMP_MSG_DAMAGE_REQUEST, control, size - 1));
    hit.enemy_hit.damage = 0;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    // Stasis, its release and a notice carry no damage.
    for (uint8_t reaction = SWMP_ENEMY_REACTION_STASIS; reaction <= SWMP_ENEMY_REACTION_NOTICE; reaction++) {
        hit.enemy_hit.reaction = reaction;
        CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
        CHECK(swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
        CHECK(back.enemy_hit.reaction == reaction && !back.enemy_hit.damage);
        hit.enemy_hit.damage = 5;
        CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
        hit.enemy_hit.damage = 0;
    }
    // An action names the attack state, and only an action does.
    hit.enemy_hit.reaction = SWMP_ENEMY_REACTION_ACTION;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    snprintf(hit.enemy_hit.action, sizeof hit.enemy_hit.action, "AttackSwordNear1");
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    CHECK(swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
    CHECK(back.enemy_hit.reaction == SWMP_ENEMY_REACTION_ACTION && !strcmp(back.enemy_hit.action, "AttackSwordNear1"));
    control[23 + SWMP_ENEMY_ACTION_SIZE - 1] = 'x';  // not terminated
    for (unsigned i = 23 + 16; i < 23 + SWMP_ENEMY_ACTION_SIZE; i++) control[i] = 'x';
    CHECK(!swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
    control[23] = ' ';
    control[23 + SWMP_ENEMY_ACTION_SIZE - 1] = 0;
    CHECK(!swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));  // not printable
    hit.enemy_hit.reaction = SWMP_ENEMY_REACTION_NOTICE;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    // A spawn names the actor, without damage, and only its owner sends it.
    hit.enemy_hit.reaction = SWMP_ENEMY_REACTION_SPAWN;
    snprintf(hit.enemy_hit.action, sizeof hit.enemy_hit.action, "Enemy_Assassin_Shooter_Junior");
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    hit.enemy_hit.attacker = 1;
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    CHECK(swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
    CHECK(back.enemy_hit.reaction == SWMP_ENEMY_REACTION_SPAWN && back.enemy_hit.owner == 1 &&
          !strcmp(back.enemy_hit.action, "Enemy_Assassin_Shooter_Junior"));
    memset(hit.enemy_hit.action, 0, sizeof hit.enemy_hit.action);
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    // A knocked or taken weapon is named, from any attacker, without damage.
    hit.enemy_hit.attacker = 2;
    for (uint8_t reaction = SWMP_ENEMY_REACTION_DISARM; reaction <= SWMP_ENEMY_REACTION_TAKEN; reaction++) {
        hit.enemy_hit.reaction = reaction;
        memset(hit.enemy_hit.action, 0, sizeof hit.enemy_hit.action);
        CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
        snprintf(hit.enemy_hit.action, sizeof hit.enemy_hit.action, "Weapon_Sword_004");
        CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
        CHECK(swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
        CHECK(back.enemy_hit.reaction == reaction && !strcmp(back.enemy_hit.action, "Weapon_Sword_004"));
        hit.enemy_hit.damage = 1;
        CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
        hit.enemy_hit.damage = 0;
    }
    // A shared weapon's placement comes from the enemy's owner only.
    hit.enemy_hit.reaction = SWMP_ENEMY_REACTION_PLACED;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    int32_t old_position = hit.enemy_hit.position_mm[0];
    hit.enemy_hit.attacker = 1;
    hit.enemy_hit.position_mm[0] = (int32_t)UINT32_C(0x9fd1c986);
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_DAMAGE_REQUEST, &hit));
    CHECK(swmp_control_decode(&back, SWMP_MSG_DAMAGE_APPLIED, control, size));
    CHECK((uint32_t)back.enemy_hit.position_mm[0] == UINT32_C(0x9fd1c986));
    hit.enemy_hit.position_mm[0] = old_position;
    hit.enemy_hit.attacker = 2;
    memset(hit.enemy_hit.action, 0, sizeof hit.enemy_hit.action);
    hit.enemy_hit.reaction = SWMP_ENEMY_REACTION_BLOWN;
    hit.enemy_hit.damage = 5;

    // The table travels on the state channel, hits on the control channel.
    uint8_t packet[SWMP_PACKET_HEADER_SIZE];
    SwmpPacketHeader h = {.version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_ACTOR_HEALTH, .session_id = 1,
                          .channel = SWMP_CHANNEL_STATE};
    CHECK(swmp_packet_encode(packet, sizeof packet, &h) == SWMP_PACKET_OK);
    h.channel = SWMP_CHANNEL_EVENT;
    CHECK(swmp_packet_encode(packet, sizeof packet, &h) == SWMP_PACKET_BAD_CHANNEL);
    h.type = SWMP_MSG_DAMAGE_APPLIED;
    h.channel = SWMP_CHANNEL_CONTROL;
    CHECK(swmp_packet_encode(packet, sizeof packet, &h) == SWMP_PACKET_OK);

    // A host and two clients: the table reaches both, a client's hit reaches the host and the other client.
    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpLobby lobbies[3];
    void (*callbacks[3])(const SwmpEnemyHit *) = {enemy_hit_0, enemy_hit_1, enemy_hit_2};
    for (unsigned i = 0; i < 3; i++) {
        swmp_lobby_init(&lobbies[i], swmp_mock_transport(mock, i));
        lobbies[i].enemy_hit_received = callbacks[i];
    }
    SwmpLobby *host = &lobbies[0];
    CHECK(swmp_lobby_host(host, &local_build, "Host", NULL, 0x5151));
    swmp_lobby_poll(host, 0);
    for (unsigned i = 1; i < 3; i++) {
        char name[SWMP_PLAYER_NAME_SIZE];
        snprintf(name, sizeof name, "Link %u", i);
        CHECK(swmp_lobby_join(&lobbies[i], &local_build, name, NULL, host->invite, 0));
        swmp_lobby_poll(&lobbies[i], 0);
    }
    swmp_lobby_poll(host, 0);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 0);
    swmp_lobby_poll(host, 0);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 0);
    CHECK(swmp_session_peer_count(&lobbies[2].session) == 3);
    in.count = 2;
    swmp_lobby_send_enemies(&lobbies[1], &in, 10);  // a client sends only the enemies it owns
    swmp_lobby_poll(host, 10);
    CHECK(!host->client_enemies[1].received_at);
    swmp_lobby_send_enemies(host, &in, 10);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 11);
    CHECK(lobbies[1].enemies.received_at == 11 && lobbies[2].enemies.table.count == 2);
    CHECK(lobbies[2].enemies.table.enemies[0].health == 72);
    CHECK(!host->enemies.received_at);
    // A client's own enemies reach the host, which sends them on to every client with its own.
    SwmpEnemyTable own = {.area_id = 9, .blood_moon_milli = SWMP_BLOOD_MOON_UNKNOWN, .count = 1};
    own.enemies[0] = (SwmpEnemyState){.id = 1, .owner = 2, .family = 0x80001234u, .position_mm = {5000, 0, 5000},
                                      .health = 13};
    swmp_lobby_send_enemies(&lobbies[2], &own, 11);
    swmp_lobby_poll(host, 12);
    CHECK(host->client_enemies[2].received_at == 12 && host->client_enemies[2].table.count == 1);
    CHECK(host->client_enemies[2].table.enemies[0].owner == 2 && host->client_enemies[2].table.enemies[0].health == 13);
    CHECK(!lobbies[1].client_enemies[2].received_at);  // a client's table goes only to the host
    swmp_lobby_send_enemies(host, &in, 111);
    swmp_lobby_poll(&lobbies[1], 112);
    CHECK(lobbies[1].enemies.table.count == 3 && lobbies[1].enemies.table.area_id == 7);
    CHECK(lobbies[1].enemies.table.enemies[2].owner == 2 && lobbies[1].enemies.table.enemies[2].id == 1 &&
          lobbies[1].enemies.table.enemies[2].health == 13);
    // A full table from the host leaves room for its clients' enemies.
    SwmpEnemyTable full = in;
    full.count = SWMP_ENEMY_SLOTS;
    for (unsigned i = 0; i < SWMP_ENEMY_SLOTS; i++)
        full.enemies[i] = (SwmpEnemyState){.id = (uint16_t)(i + 1), .family = 0x80001234u, .health = 1};
    swmp_lobby_send_enemies(&lobbies[2], &own, 211);
    swmp_lobby_poll(host, 211);
    swmp_lobby_send_enemies(host, &full, 212);
    swmp_lobby_poll(&lobbies[1], 213);
    CHECK(lobbies[1].enemies.table.count == SWMP_ENEMY_SLOTS);
    CHECK(lobbies[1].enemies.table.enemies[SWMP_ENEMY_SLOTS - 1].owner == 2);
    CHECK(lobbies[1].enemies.table.enemies[SWMP_ENEMY_SLOTS - 2].owner == 0);
    // A stale client table is not sent on.
    swmp_lobby_send_enemies(host, &in, 212 + SWMP_POSITION_TIMEOUT_MS);
    swmp_lobby_poll(&lobbies[1], 213 + SWMP_POSITION_TIMEOUT_MS);
    CHECK(lobbies[1].enemies.table.count == 2);
    in.enemies[0].health = 60;
    swmp_lobby_send_enemies(host, &in, 213 + SWMP_POSITION_TIMEOUT_MS);  // too soon after the last table
    swmp_lobby_poll(&lobbies[1], 214 + SWMP_POSITION_TIMEOUT_MS);
    CHECK(lobbies[1].enemies.table.enemies[0].health == 72);

    CHECK(swmp_lobby_send_enemy_hit(&lobbies[1], &hit.enemy_hit));
    swmp_lobby_poll(host, 20);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 20);
    CHECK(enemy_hit_counts[0] == 1 && enemy_hits[0][0].attacker == 1 && enemy_hits[0][0].damage == 5);
    CHECK(enemy_hit_counts[2] == 1 && enemy_hits[2][0].attacker == 1 && enemy_hits[2][0].id == 1);
    CHECK(enemy_hits[2][0].position_mm[2] == 1814000);  // the host passes the attacker's copy's position on
    CHECK(enemy_hit_counts[1] == 0);  // the attacker already played its own hit
    // A client cannot report another peer's hit.
    SwmpControl forged = hit;
    forged.enemy_hit.attacker = 1;
    CHECK(raw_control(&lobbies[2].transport, lobbies[2].links[0].connection, SWMP_MSG_DAMAGE_REQUEST, 2,
                      host->session.session_id, 100, &forged));
    swmp_lobby_poll(host, 21);
    CHECK(enemy_hit_counts[0] == 1);
    // The host's own hit reaches every client.
    CHECK(swmp_lobby_send_enemy_hit(host, &hit.enemy_hit));
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 22);
    CHECK(enemy_hit_counts[1] == 1 && enemy_hits[1][0].attacker == 0);
    CHECK(enemy_hit_counts[2] == 2 && enemy_hits[2][1].attacker == 0);
    swmp_mock_destroy(mock);
}


static SwmpPlayerHit player_hits[SWMP_MAX_PEERS][4];
static unsigned player_hit_counts[SWMP_MAX_PEERS];
#define PLAYER_HIT_CALLBACK(n) \
    static void player_hit_##n(const SwmpPlayerHit *hit) { \
        if (player_hit_counts[n] < 4) player_hits[n][player_hit_counts[n]] = *hit; \
        player_hit_counts[n]++; \
    }
PLAYER_HIT_CALLBACK(0)
PLAYER_HIT_CALLBACK(1)
PLAYER_HIT_CALLBACK(2)

static SwmpHorseHit horse_hits[3];
static void horse_hit_0(const SwmpHorseHit *hit) { horse_hits[0] = *hit; }
static void horse_hit_1(const SwmpHorseHit *hit) { horse_hits[1] = *hit; }
static void horse_hit_2(const SwmpHorseHit *hit) { horse_hits[2] = *hit; }

static void horse_test(void) {
    // Packed rotations keep their direction, whichever component is the largest.
    const float turns[][4] = {{0, 0, 0, 1}, {1, 0, 0, 0}, {0, -1, 0, 0}, {0.5f, -0.5f, 0.5f, -0.5f}, {0.1f, 0.7f, -0.1f, 0.7f}};
    for (unsigned i = 0; i < sizeof turns / sizeof *turns; i++) {
        float q[4], dot = 0;
        swmp_unpack_rotation(swmp_pack_rotation(turns[i]), q);
        for (unsigned k = 0; k < 4; k++) dot += q[k] * turns[i][k];
        CHECK(dot * dot > 0.9999f);
    }

    SwmpPlayerSnapshot rider = {.peer_id = 1, .area_id = 1, .ragdoll = SWMP_POSE_RIDER}, shown;
    rider.rider.mask[0] = 0x0b;
    rider.rider.mask[SWMP_RIDER_MASK_SIZE - 1] = 1;
    rider.rider.root_mm[1][2] = -1234;
    rider.rider.rotation[3] = 77;
    rider.rider.rotation[SWMP_RAGDOLL_BONES - 1] = 99;
    uint8_t snapshot[SWMP_PLAYER_SNAPSHOT_MAX_SIZE];
    size_t size = swmp_player_snapshot_encode(snapshot, sizeof snapshot, &rider);
    CHECK(size == SWMP_PLAYER_SNAPSHOT_SIZE + SWMP_RIDER_MASK_SIZE + 12 + 4 * 4);
    CHECK(swmp_player_snapshot_decode(&shown, snapshot, size) == size);
    CHECK(shown.ragdoll == SWMP_POSE_RIDER && !memcmp(&shown.rider, &rider.rider, sizeof shown.rider));
    CHECK(!swmp_player_snapshot_decode(&shown, snapshot, size - 1));
    rider.rider.mask[0] = 0x08;  // the two root bones are always there
    CHECK(!swmp_player_snapshot_encode(snapshot, sizeof snapshot, &rider));

    SwmpHorseTable table = {.peer = 1, .count = 2, .area_id = 1, .sampled_ms = 500}, back;
    table.horses[0] = (SwmpHorseState){.id = SWMP_HORSE_OWN_ID, .origin = 1, .claim = 3, .registered = 2,
        .flags = SWMP_HORSE_RIDDEN, .actor = 5, .mane = 2, .saddle = 8, .reins = 3, .state = 4, .warp_amount = 9, .warps = 6,
        .placement = 0x1234, .position_mm = {-1041600, 251400, 1812100}, .rotation = 42, .health = 200, .bone_count = 2,
        .root_mm = {{1, -2, 3}, {4, 5, -6}}, .bones = {7, 8}};
    table.horses[1] = (SwmpHorseState){.id = 1, .origin = 0, .actor = 1};
    uint8_t data[SWMP_HORSE_TABLE_MAX_SIZE];
    size = swmp_horse_table_encode(data, sizeof data, &table);
    CHECK(size == SWMP_HORSE_TABLE_HEADER_SIZE + 2 * SWMP_HORSE_STATE_SIZE + 8);
    CHECK(swmp_horse_table_decode(&back, data, size) == size && !memcmp(&back, &table, sizeof back));
    CHECK(!swmp_horse_table_decode(&back, data, size - 1));
    table.horses[1] = table.horses[0];
    CHECK(!swmp_horse_table_encode(data, sizeof data, &table));  // the same horse twice
    table.horses[1] = (SwmpHorseState){.id = SWMP_HORSE_OWN_ID, .origin = 0, .registered = 2, .actor = 1};
    CHECK(!swmp_horse_table_encode(data, sizeof data, &table));  // another player's registered horse
    table.count = 1;

    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpLobby lobbies[3];
    void (*callbacks[3])(const SwmpHorseHit *) = {horse_hit_0, horse_hit_1, horse_hit_2};
    for (unsigned i = 0; i < 3; i++) {
        swmp_lobby_init(&lobbies[i], swmp_mock_transport(mock, i));
        lobbies[i].horse_hit_received = callbacks[i];
    }
    CHECK(swmp_lobby_host(&lobbies[0], &local_build, "Host", NULL, 0x5353));
    swmp_lobby_poll(&lobbies[0], 0);
    for (unsigned i = 1; i < 3; i++) {
        CHECK(swmp_lobby_join(&lobbies[i], &local_build, i == 1 ? "A" : "B", NULL, lobbies[0].invite, 0));
        swmp_lobby_poll(&lobbies[i], 0);
    }
    for (unsigned round = 0; round < 2; round++)
        for (unsigned i = 0; i < 3; i++) swmp_lobby_poll(&lobbies[i], 0);
    CHECK(swmp_session_peer_count(&lobbies[2].session) == 3);

    // A client's table reaches the other client through the host, which doesn't repeat it as new.
    swmp_lobby_send_horses(&lobbies[1], &table, 100);
    swmp_lobby_poll(&lobbies[0], 100);
    CHECK(lobbies[0].horses[1].received_at == 100 && lobbies[0].horses[1].table.horses[0].bones[1] == 8);
    SwmpHorseTable own = {.peer = 0, .area_id = 1, .sampled_ms = 9};
    swmp_lobby_send_horses(&lobbies[0], &own, 110);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 110);
    CHECK(lobbies[2].horses[1].received_at == 110 && lobbies[2].horses[1].table.horses[0].claim == 3);
    CHECK(lobbies[2].horses[0].received_at == 110 && !lobbies[1].horses[1].received_at);
    swmp_lobby_send_horses(&lobbies[0], &own, 200);
    swmp_lobby_poll(&lobbies[2], 200);
    CHECK(lobbies[2].horses[1].received_at == 110);

    // Damage goes only to the game that runs the horse.
    SwmpHorseHit hit = {.target = 0, .origin = 0, .id = 7, .damage = 12};
    CHECK(swmp_lobby_send_horse_hit(&lobbies[1], &hit));
    hit.target = 2;
    CHECK(swmp_lobby_send_horse_hit(&lobbies[1], &hit));
    hit.target = 1;
    CHECK(!swmp_lobby_send_horse_hit(&lobbies[1], &hit));
    for (unsigned i = 0; i < 3; i++) swmp_lobby_poll(&lobbies[i], 210);
    CHECK(horse_hits[0].attacker == 1 && horse_hits[0].id == 7 && horse_hits[0].damage == 12);
    CHECK(horse_hits[2].attacker == 1 && horse_hits[2].target == 2 && !horse_hits[1].id);

    // Enemy poses: a leader's table reaches the other client through the host.
    static SwmpEnemyPoseTable poses, pose_back;
    poses = (SwmpEnemyPoseTable){.peer = 1, .count = 2, .area_id = 1, .sampled_ms = 700};
    poses.enemies[0] = (SwmpEnemyPose){.id = 4, .owner = 0, .family = 0x1234, .position_mm = {-1041600, 251400, 1812100},
        .rotation = 42, .bone_count = 3, .root_mm = {{1, -2, 3}, {4, 5, -6}}, .bones = {7, 8, 9}};
    poses.enemies[1] = (SwmpEnemyPose){.id = 4, .owner = 1, .family = 0x99, .bone_count = SWMP_ENEMY_POSE_BONES};
    static uint8_t pose_data[SWMP_ENEMY_POSE_TABLE_MAX_SIZE];
    size = swmp_enemy_pose_table_encode(pose_data, sizeof pose_data, &poses);
    CHECK(size == SWMP_ENEMY_POSE_HEADER_SIZE + 2 * SWMP_ENEMY_POSE_STATE_SIZE + 4 * (3 + SWMP_ENEMY_POSE_BONES));
    CHECK(swmp_enemy_pose_table_decode(&pose_back, pose_data, size) == size && !memcmp(&pose_back, &poses, sizeof poses));
    CHECK(!swmp_enemy_pose_table_decode(&pose_back, pose_data, size - 1));
    poses.enemies[1].owner = 0;
    CHECK(!swmp_enemy_pose_table_encode(pose_data, sizeof pose_data, &poses));  // the same enemy twice
    poses.enemies[1].owner = 1;
    poses.enemies[1].bone_count = SWMP_POSE_ROOTS;
    CHECK(!swmp_enemy_pose_table_encode(pose_data, sizeof pose_data, &poses));  // no bones past the roots
    poses.count = 1;
    swmp_lobby_send_enemy_poses(&lobbies[1], &poses, 300);
    swmp_lobby_poll(&lobbies[0], 300);
    CHECK(lobbies[0].enemy_poses[1].received_at == 300 && lobbies[0].enemy_poses[1].table.enemies[0].bones[2] == 9);
    SwmpEnemyPoseTable none = {.peer = 0, .area_id = 1, .sampled_ms = 10};
    swmp_lobby_send_enemy_poses(&lobbies[0], &none, 310);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 310);
    CHECK(lobbies[2].enemy_poses[1].received_at == 310 && lobbies[2].enemy_poses[1].table.enemies[0].family == 0x1234);
    CHECK(!lobbies[2].enemy_poses[0].received_at && !lobbies[1].enemy_poses[1].received_at);
    swmp_mock_destroy(mock);
}

static void pvp_test(void) {
    SwmpControl hit = {.player_hit = {.attacker = 1, .target = 2, .element = SWMP_PVP_ELEMENT_FIRE,
                                      .source = SWMP_PVP_SOURCE_ARROW, .damage = 9,
                                      .position_mm = {-1041600, 251400, 1812100}}};
    uint8_t control[SWMP_CONTROL_MAX_SIZE];
    size_t size;
    SwmpControl back;
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &hit));
    CHECK(size == SWMP_PLAYER_HIT_SIZE);
    CHECK(swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size));
    CHECK(back.player_hit.attacker == 1 && back.player_hit.target == 2 && back.player_hit.damage == 9);
    CHECK(back.player_hit.element == SWMP_PVP_ELEMENT_FIRE && back.player_hit.source == SWMP_PVP_SOURCE_ARROW);
    CHECK(back.player_hit.position_mm[0] == -1041600 && back.player_hit.position_mm[1] == 251400 &&
          back.player_hit.position_mm[2] == 1812100);
    CHECK(!swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size - 1));
    control[2] = SWMP_PVP_ELEMENT_COUNT;
    CHECK(!swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size));
    control[2] = SWMP_PVP_ELEMENT_NONE;
    control[3] = SWMP_PVP_SOURCE_COUNT;
    CHECK(!swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size));
    control[3] = SWMP_PVP_SOURCE_MELEE;
    control[1] = 1;  // a player does not hit itself
    CHECK(!swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size));
    // A Bomb Arrow's blast carries no damage of its own; a hit without damage or element is nothing.
    SwmpControl blast = hit;
    blast.player_hit.damage = 0;
    blast.player_hit.element = SWMP_PVP_ELEMENT_BLAST;
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &blast));
    blast.player_hit.element = SWMP_PVP_ELEMENT_NONE;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &blast));
    blast.player_hit.damage = SWMP_PVP_DAMAGE_MAX + 1;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &blast));
    blast.player_hit.damage = 4;
    blast.player_hit.target = SWMP_MAX_PEERS;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &blast));
    // A splash is a burst near the target: an element, and no damage of its own.
    SwmpControl splash = hit;
    splash.player_hit.source = SWMP_PVP_SOURCE_SPLASH;
    splash.player_hit.damage = 0;
    CHECK(swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &splash));
    CHECK(swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size));
    CHECK(back.player_hit.source == SWMP_PVP_SOURCE_SPLASH && back.player_hit.element == SWMP_PVP_ELEMENT_FIRE);
    control[4] = 3;  // with damage
    CHECK(!swmp_control_decode(&back, SWMP_MSG_PLAYER_HIT, control, size));
    splash.player_hit.element = SWMP_PVP_ELEMENT_NONE;
    CHECK(!swmp_control_encode(control, sizeof control, &size, SWMP_MSG_PLAYER_HIT, &splash));

    uint8_t packet[SWMP_PACKET_HEADER_SIZE];
    SwmpPacketHeader h = {.version = SWMP_PROTOCOL_VERSION, .type = SWMP_MSG_PLAYER_HIT, .session_id = 1,
                          .channel = SWMP_CHANNEL_CONTROL};
    CHECK(swmp_packet_encode(packet, sizeof packet, &h) == SWMP_PACKET_OK);
    h.channel = SWMP_CHANNEL_STATE;
    CHECK(swmp_packet_encode(packet, sizeof packet, &h) == SWMP_PACKET_BAD_CHANNEL);

    // A host and two clients. The host's position batches carry its PvP option; hits pass only while it is on.
    SwmpMock *mock = swmp_mock_create();
    CHECK(mock);
    if (!mock) return;
    SwmpLobby lobbies[3];
    void (*callbacks[3])(const SwmpPlayerHit *) = {player_hit_0, player_hit_1, player_hit_2};
    for (unsigned i = 0; i < 3; i++) {
        swmp_lobby_init(&lobbies[i], swmp_mock_transport(mock, i));
        lobbies[i].player_hit_received = callbacks[i];
    }
    SwmpLobby *host = &lobbies[0];
    CHECK(swmp_lobby_host(host, &local_build, "Host", NULL, 0x5252));
    swmp_lobby_poll(host, 0);
    for (unsigned i = 1; i < 3; i++) {
        char name[SWMP_PLAYER_NAME_SIZE];
        snprintf(name, sizeof name, "Link %u", i);
        CHECK(swmp_lobby_join(&lobbies[i], &local_build, name, NULL, host->invite, 0));
        swmp_lobby_poll(&lobbies[i], 0);
    }
    swmp_lobby_poll(host, 0);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 0);
    swmp_lobby_poll(host, 0);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 0);
    CHECK(swmp_session_peer_count(&lobbies[2].session) == 3);
    CHECK(!swmp_lobby_send_player_hit(&lobbies[1], &hit.player_hit));  // off until the host says otherwise

    SwmpPlayerSnapshot position = {.area_id = 1};
    host->pvp = true;
    lobbies[1].pvp = true;  // a client's own value is not sent: only the host's batch sets it
    swmp_lobby_send_state(&lobbies[1], &position, NULL, 100);
    swmp_lobby_poll(host, 100);
    CHECK(host->pvp);
    swmp_lobby_send_state(host, &position, NULL, 100);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 101);
    CHECK(lobbies[1].pvp && lobbies[2].pvp);

    CHECK(swmp_lobby_send_player_hit(&lobbies[1], &hit.player_hit));
    swmp_lobby_poll(host, 110);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 110);
    CHECK(player_hit_counts[0] == 1 && player_hits[0][0].attacker == 1 && player_hits[0][0].target == 2);
    CHECK(player_hit_counts[2] == 1 && player_hits[2][0].damage == 9 &&
          player_hits[2][0].element == SWMP_PVP_ELEMENT_FIRE && player_hits[2][0].position_mm[1] == 251400);
    CHECK(player_hit_counts[1] == 0);  // the attacker found its own hit
    // A client cannot report another peer's hit.
    SwmpControl forged = hit;
    forged.player_hit.attacker = 1;
    forged.player_hit.target = 0;
    CHECK(raw_control(&lobbies[2].transport, lobbies[2].links[0].connection, SWMP_MSG_PLAYER_HIT, 2,
                      host->session.session_id, 100, &forged));
    swmp_lobby_poll(host, 111);
    CHECK(player_hit_counts[0] == 1);
    // The host's own hit reaches every client.
    SwmpPlayerHit own = {.target = 1, .source = SWMP_PVP_SOURCE_MELEE, .damage = 5};
    CHECK(swmp_lobby_send_player_hit(host, &own));
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 112);
    CHECK(player_hit_counts[1] == 1 && player_hits[1][0].attacker == 0 && player_hits[1][0].damage == 5);
    CHECK(player_hit_counts[2] == 2 && player_hits[2][1].target == 1);

    // The host turns PvP off: its next batch tells the clients, and it passes no hit on.
    host->pvp = false;
    swmp_lobby_send_state(host, &position, NULL, 200);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 201);
    CHECK(!lobbies[1].pvp && !lobbies[2].pvp);
    // The host's level sensor points ride in its batches; a client's are never taken.
    CHECK(!lobbies[1].level_valid);
    host->level_valid = true;
    host->level[0] = 30500.0f;
    host->level[1] = 366.0f;
    host->level[2] = 427.0f;
    lobbies[2].level_valid = true;
    lobbies[2].level[0] = 1.0f;
    swmp_lobby_send_state(&lobbies[2], &position, NULL, 300);
    swmp_lobby_poll(host, 300);
    CHECK(host->level[0] == 30500.0f);
    swmp_lobby_send_state(host, &position, NULL, 300);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 301);
    CHECK(lobbies[1].level_valid && lobbies[1].level[0] == 30500.0f && lobbies[1].level[2] == 427.0f);
    CHECK(lobbies[2].level_valid && lobbies[2].level[1] == 366.0f);
    host->level[1] = -1.0f;  // out of range: the host sends none
    swmp_lobby_send_state(host, &position, NULL, 400);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 401);
    CHECK(!lobbies[1].level_valid && !lobbies[2].level_valid);
    CHECK(!swmp_lobby_send_player_hit(&lobbies[1], &hit.player_hit));
    forged.player_hit.attacker = 2;
    CHECK(raw_control(&lobbies[2].transport, lobbies[2].links[0].connection, SWMP_MSG_PLAYER_HIT, 2,
                      host->session.session_id, 101, &forged));
    swmp_lobby_poll(host, 402);
    for (unsigned i = 1; i < 3; i++) swmp_lobby_poll(&lobbies[i], 402);
    CHECK(player_hit_counts[0] == 1 && player_hit_counts[1] == 1);
    swmp_mock_destroy(mock);
}

int main(void) {
    packet_test();
    snapshot_test();
    ragdoll_snapshot_test();
    host_session_test();
    client_session_test();
    control_test();
    lobby_test();
    lobby_edge_test();
    lobby_backpressure_test();
    enemy_test();
    pvp_test();
    horse_test();
    mock_test();
    if (failures) {
        fprintf(stderr, "multiplayer core: %d failure(s)\n", failures);
        return 1;
    }
    puts("multiplayer core: ok");
    return 0;
}

