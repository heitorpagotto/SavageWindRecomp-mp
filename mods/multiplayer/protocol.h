// Savage Wind Multiplayer wire protocol. This core is independent of the game runtime and contains no game data.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SWMP_PROTOCOL_VERSION 37u
#define SWMP_MAX_PEERS 8u
#define SWMP_PLAYER_NAME_SIZE 32u
#define SWMP_HOST_PEER 0u
#define SWMP_UNASSIGNED_PEER 0xffu
#define SWMP_PACKET_HEADER_SIZE 32u
#define SWMP_ITEM_SLOTS 12u
#define SWMP_PLAYER_SNAPSHOT_SIZE (132u + 19u * SWMP_ITEM_SLOTS)
#define SWMP_RAGDOLL_BONES 121u
#define SWMP_RAGDOLL_BASIS_SCALE 4096
#define SWMP_RAGDOLL_BASIS_LIMIT (4 * SWMP_RAGDOLL_BASIS_SCALE)
#define SWMP_RAGDOLL_OFFSET_LIMIT_MM 8000
#define SWMP_PLAYER_SNAPSHOT_MAX_SIZE (SWMP_PLAYER_SNAPSHOT_SIZE + 24u * SWMP_RAGDOLL_BONES)
#define SWMP_RIDER_MASK_SIZE ((SWMP_RAGDOLL_BONES + 7u) / 8u)
#define SWMP_GEAR_OFFSET_LIMIT_MM 3000
#define SWMP_HELD_MATERIAL_LIMIT 5u
#define SWMP_WEATHER_FORECAST_SLOTS 5u
#define SWMP_ENVIRONMENT_SIZE (5u + SWMP_WEATHER_FORECAST_SLOTS)
#define SWMP_DAY_MILLI 360000u  // TimeMgr uses 360 units per day.
#define SWMP_WEATHER_TYPES 9u
#define SWMP_WEATHER_UNAVAILABLE 255u
#define SWMP_MAX_PAYLOAD_SIZE (64u * 1024u)
#define SWMP_BLUR_LENGTH_UNIT 0.0005f
#define SWMP_BLUR_LENGTH_MAX 31u

typedef enum {
    SWMP_CHANNEL_CONTROL = 0,  // reliable, ordered: connection and lobby messages
    SWMP_CHANNEL_STATE = 1,    // unreliable, unordered: latest player state wins
    SWMP_CHANNEL_EVENT = 2,    // reliable, ordered: gameplay transactions
    SWMP_CHANNEL_COUNT
} SwmpChannel;

typedef enum {
    SWMP_MSG_HELLO = 1,
    SWMP_MSG_WELCOME = 2,
    SWMP_MSG_REJECT = 3,
    SWMP_MSG_PEER_JOINED = 4,
    SWMP_MSG_PEER_LEFT = 5,
    SWMP_MSG_START = 6,
    SWMP_MSG_PING = 7,
    SWMP_MSG_PONG = 8,

    SWMP_MSG_PLAYER_SNAPSHOT = 16,
    SWMP_MSG_EQUIPMENT = 17,
    SWMP_MSG_ITEM_PICKUP = 18,

    SWMP_MSG_DAMAGE_REQUEST = 32,
    SWMP_MSG_DAMAGE_APPLIED = 33,
    SWMP_MSG_ACTOR_HEALTH = 34,
    SWMP_MSG_PLAYER_HIT = 35,
    SWMP_MSG_HORSES = 36,
    SWMP_MSG_HORSE_HIT = 37,
    SWMP_MSG_ENEMY_POSES = 38,

    SWMP_MSG_FLAG_TRANSACTION = 48,
    SWMP_MSG_CHEST_REWARD = 49,
    SWMP_MSG_WORLD_PHASE = 50,

    SWMP_MSG_RESYNC_REQUEST = 64,
    SWMP_MSG_RESYNC_SNAPSHOT = 65
} SwmpMessageType;

enum {
    SWMP_FLAG_REQUEST = 1u << 0,
    SWMP_FLAG_RESPONSE = 1u << 1,
    SWMP_FLAG_CRITICAL = 1u << 2,
    SWMP_FLAG_KNOWN = SWMP_FLAG_REQUEST | SWMP_FLAG_RESPONSE | SWMP_FLAG_CRITICAL
};

typedef struct {
    uint16_t version;
    uint8_t type;
    uint8_t flags;
    uint32_t payload_size;
    uint64_t session_id;  // identifies a session; transport encryption provides secrecy
    uint8_t sender_peer;
    uint8_t channel;
    uint32_t sequence;
    uint32_t tick;        // message-specific tick (host membership epoch for lobby position traffic)
} SwmpPacketHeader;

typedef enum {
    SWMP_PACKET_OK = 0,
    SWMP_PACKET_BUFFER_TOO_SMALL,
    SWMP_PACKET_BAD_MAGIC,
    SWMP_PACKET_BAD_VERSION,
    SWMP_PACKET_BAD_TYPE,
    SWMP_PACKET_BAD_FLAGS,
    SWMP_PACKET_BAD_CHANNEL,
    SWMP_PACKET_BAD_PEER,
    SWMP_PACKET_BAD_RESERVED,
    SWMP_PACKET_BAD_PAYLOAD_SIZE,
    SWMP_PACKET_SIZE_MISMATCH
} SwmpPacketError;

// Integers are encoded in network byte order. The output buffer includes the payload after the header; this function
// writes only the header but checks that the entire declared packet fits.
SwmpPacketError swmp_packet_encode(uint8_t *out, size_t out_size, const SwmpPacketHeader *header);
SwmpPacketError swmp_packet_decode(SwmpPacketHeader *header, const uint8_t *packet, size_t packet_size);
const char *swmp_packet_error_string(SwmpPacketError error);

enum {
    SWMP_PLAYER_GROUNDED = 1u << 0,
    SWMP_PLAYER_GLIDING = 1u << 1,
    SWMP_PLAYER_CROUCHING = 1u << 2,
    SWMP_PLAYER_GUARDING = 1u << 3,
    SWMP_PLAYER_DEAD = 1u << 4,
    SWMP_PLAYER_WEAPON_POSE = 1u << 5,
    SWMP_PLAYER_SHIELD_POSE = 1u << 6,
    SWMP_PLAYER_BOW_POSE = 1u << 7,
    SWMP_PLAYER_STATE_KNOWN = SWMP_PLAYER_GROUNDED | SWMP_PLAYER_GLIDING | SWMP_PLAYER_CROUCHING |
                              SWMP_PLAYER_GUARDING | SWMP_PLAYER_DEAD |
                              SWMP_PLAYER_WEAPON_POSE | SWMP_PLAYER_SHIELD_POSE | SWMP_PLAYER_BOW_POSE
};

typedef enum {
    SWMP_GEAR_WEAPON,
    SWMP_GEAR_SHIELD,
    SWMP_GEAR_BOW,
    SWMP_GEAR_SLOTS
} SwmpGearSlot;

typedef enum {
    SWMP_GEAR_FAMILY_NONE,
    SWMP_GEAR_FAMILY_SWORD,
    SWMP_GEAR_FAMILY_LSWORD,
    SWMP_GEAR_FAMILY_SPEAR,
    SWMP_GEAR_FAMILY_SHIELD,
    SWMP_GEAR_FAMILY_BOW,
    SWMP_GEAR_FAMILY_COUNT
} SwmpGearFamily;

enum { SWMP_GEAR_NONE = 0, SWMP_GEAR_VARIANTS = 1000 };

// Match the numeric suffix of a stock Weapon_<family>_NNN actor.
#define SWMP_GEAR_ID(family, variant) (SWMP_GEAR_FAMILY_##family * SWMP_GEAR_VARIANTS + (variant))

static inline SwmpGearFamily swmp_gear_family(uint16_t id) {
    unsigned family = id / SWMP_GEAR_VARIANTS;
    return id % SWMP_GEAR_VARIANTS && family < SWMP_GEAR_FAMILY_COUNT ?
        (SwmpGearFamily)family : SWMP_GEAR_FAMILY_NONE;
}

typedef enum {
    SWMP_ARMOR_HEAD,
    SWMP_ARMOR_UPPER,
    SWMP_ARMOR_LOWER,
    SWMP_ARMOR_SLOTS
} SwmpArmorSlot;

enum { SWMP_ARMOR_DYE_MAX = 15 };

typedef struct {
    uint16_t id[SWMP_GEAR_SLOTS];  // family and numeric variant, resolved against installed resources
    uint32_t armor[SWMP_ARMOR_SLOTS];  // installed model identities, zero for the default appearance
    uint8_t armor_dye[SWMP_ARMOR_SLOTS];  // zero selects the native undyed palette
} SwmpGearSet;

typedef struct {
    uint32_t revision;  // zero until the owner advertises its first equipment change
    SwmpGearSet gear;
} SwmpEquipment;

typedef struct {
    int16_t offset_mm[3];  // relative to Link's yaw frame
    int16_t rotation[3];  // relative pitch, yaw, roll as signed turn fractions
} SwmpGearPose;

typedef struct {
    uint32_t model;
    uint16_t instance;    // changes when the owner reuses this slot
    int16_t offset_cm[3]; // world axes, relative to snapshot position
    int16_t rotation[3];  // world pitch, yaw, roll as signed turn fractions
    bool collectible;     // the owner allows peers to claim this instance
    bool released;        // use the stock world actor for a released item
    bool exploded;        // a released Remote Bomb detonated, or a Cryonis pillar broke, at this pose
    // Nonzero while this peer carries or last threw another peer's Remote Bomb: the owner's peer
    // index plus one. The instance is the owner's, and only the owner places its bomb at this pose.
    // With exploded, this peer broke the owner's Cryonis pillar, and the owner breaks its own.
    uint8_t carried_for;
} SwmpItemPose;

typedef enum {
    SWMP_ARROW_NONE,
    SWMP_ARROW_NORMAL,
    SWMP_ARROW_FIRE,
    SWMP_ARROW_ICE,
    SWMP_ARROW_SHOCK,
    SWMP_ARROW_BOMB,
    SWMP_ARROW_ANCIENT,
    SWMP_ARROW_COUNT,
} SwmpArrow;

typedef enum {
    SWMP_BOW_ANIM_NONE,
    SWMP_BOW_ANIM_HOLD,
    SWMP_BOW_ANIM_EQUIPPED,
    SWMP_BOW_ANIM_DRAW,
    SWMP_BOW_ANIM_SHOOT,
    SWMP_BOW_ANIM_NEUTRAL,
    SWMP_BOW_ANIM_CAMERA_PAUSE,
    SWMP_BOW_ANIM_COUNT,
} SwmpBowAnimation;

typedef enum {
    SWMP_SHIELD_ANIM_NONE,
    SWMP_SHIELD_ANIM_OFF,
    SWMP_SHIELD_ANIM_ON,
    SWMP_SHIELD_ANIM_EQUIP_ON,
    SWMP_SHIELD_ANIM_EQUIP_OFF,
    SWMP_SHIELD_ANIM_TRANSFORM,
    SWMP_SHIELD_ANIM_FOLD,
    SWMP_SHIELD_ANIM_COUNT,
} SwmpShieldAnimation;

typedef enum {
    SWMP_HORSE_NONE,
    SWMP_HORSE_WAIT,
    SWMP_HORSE_WALK,
    SWMP_HORSE_TROT,
    SWMP_HORSE_CANTER,
    SWMP_HORSE_GALLOP,
    SWMP_HORSE_BACK,
    SWMP_HORSE_JUMP,
    SWMP_HORSE_REAR,
    SWMP_HORSE_RODEO,
    SWMP_HORSE_GAIT_COUNT,
} SwmpHorseGait;

typedef enum {
    SWMP_RUNE_NONE,
    SWMP_RUNE_MAGNESIS,
    SWMP_RUNE_STASIS,
    SWMP_RUNE_CRYONIS,
    SWMP_RUNE_AMIIBO,
    SWMP_RUNE_SCOPE,  // the Slate held up for the scope, with no rune effect
    SWMP_RUNE_BOMB,   // the Slate raised to create or detonate a Remote Bomb
    SWMP_RUNE_COUNT,
} SwmpRune;

// PvP (the host's option): a hit on another player. The attacker's game finds it, the host checks and passes it on,
// and the target's own game applies it. An element plays its native burst on the target.
typedef enum {
    SWMP_PVP_ELEMENT_NONE,
    SWMP_PVP_ELEMENT_FIRE,
    SWMP_PVP_ELEMENT_ICE,
    SWMP_PVP_ELEMENT_SHOCK,
    SWMP_PVP_ELEMENT_BLAST,  // a Bomb Arrow's explosion at the hit position
    SWMP_PVP_ELEMENT_COUNT,
} SwmpPvpElement;

typedef enum {
    SWMP_PVP_SOURCE_MELEE,
    SWMP_PVP_SOURCE_ARROW,
    SWMP_PVP_SOURCE_ROD,
    // A burst near the target, not on it (a Bomb, Fire, Ice or Shock Arrow, a rod's bullet): the target's game plays
    // the element's native burst at the position, and only that burst hurts Link. It carries no damage.
    SWMP_PVP_SOURCE_SPLASH,
    SWMP_PVP_SOURCE_COUNT,
} SwmpPvpSource;

// The host's level sensor (1.9.0: the overall, weapon and enemy points its save's defeated enemies give), which
// decides how far each enemy placement ranks up as it loads. Clients use it, so every peer loads the same enemy
// (a silver Bokoblin for the host is one for everyone). Sent in the host's position batches, after the environment.
#define SWMP_LEVEL_SIZE 12u
#define SWMP_LEVEL_POINTS_MAX 1000000.0f

// Quarter hearts: the most a hit can take, above any native attack.
#define SWMP_PVP_DAMAGE_MAX 4000u

static inline unsigned swmp_gear_pose_flag(SwmpGearSlot slot) {
    return SWMP_PLAYER_WEAPON_POSE << slot;
}

bool swmp_gear_set_valid(SwmpGearSet gear);

typedef struct {
    // Column-major 3x4 transform. Translation is in millimeters relative to the
    // snapshot position. The basis uses SWMP_RAGDOLL_BASIS_SCALE units per 1.0.
    int16_t matrix[12];
} SwmpRagdollBone;

// A posed skeleton without its bone lengths: the world rotation of each sent bone (swmp_pack_rotation), and where the
// first two bones (the root and the skeleton's root) are relative to the actor. The receiver's own copy of the
// skeleton gives the other bones' offsets from their parents.
#define SWMP_POSE_ROOTS 2u

uint32_t swmp_pack_rotation(const float q[4]);  // x, y, z, w
void swmp_unpack_rotation(uint32_t packed, float q[4]);

enum {
    SWMP_POSE_CLIP,     // the remote Link plays his action's clip
    SWMP_POSE_RAGDOLL,  // SwmpPlayerSnapshot.bones
    SWMP_POSE_RIDER,    // SwmpPlayerSnapshot.rider
    SWMP_POSE_COUNT,
};

// Link on a horse, getting on or getting off. Bones outside the mask (face, fingers) keep the clip's pose.
typedef struct {
    uint8_t mask[SWMP_RIDER_MASK_SIZE];
    int16_t root_mm[SWMP_POSE_ROOTS][3];
    uint32_t rotation[SWMP_RAGDOLL_BONES];  // indexed by bone, valid for the bones in the mask
} SwmpRiderPose;

static inline bool swmp_rider_bone(const SwmpRiderPose *pose, unsigned bone) {
    return (pose->mask[bone / 8] >> (bone % 8)) & 1;
}

// A compact, renderer-independent state sample. Area and phase identify which world instance can see the sample.
// Equipment is sent separately and referenced by a monotonically increasing revision.
typedef struct {
    uint8_t peer_id;
    uint8_t flags;
    uint16_t action;
    uint32_t area_id;
    uint32_t phase_id;
    int32_t position_mm[3];
    int16_t rotation[3];       // pitch, yaw, roll as signed turn fractions
    int16_t velocity_cm_s[3];
    uint16_t health_q4;
    uint16_t stamina_q4;
    uint32_t equipment_revision;
    SwmpGearPose gear_pose[SWMP_GEAR_SLOTS];
    uint8_t nocked_arrow;  // SwmpArrow, valid with a bow pose
    uint8_t bow_animation; // SwmpBowAnimation, valid with a bow pose
    uint8_t shield_animation; // SwmpShieldAnimation, valid with a shield pose
    uint8_t animation_activation; // nonzero for a tracked clip instance
    uint8_t animation_phase;      // 1..255 maps to [0, 1], zero if unavailable
    SwmpGearPose arrow_pose;
    uint32_t sampled_ms;          // low 32 bits of the owning game's monotonic sample time
    uint8_t held_materials;       // drives Link's upper-body carry pose over locomotion
    uint8_t warp_amount;          // native model dissolve, from fully visible (0) to hidden (255)
    SwmpItemPose items[SWMP_ITEM_SLOTS];
    uint8_t horse_gait;           // SwmpHorseGait, zero outside a horse ride
    uint8_t horse_phase;          // 1..255 maps to [0, 1], zero if unavailable
    SwmpGearPose horse_pose;      // horse actor relative to the same Link snapshot as equipment
    uint8_t rune;                 // SwmpRune, nonzero while the Slate is raised
    bool torch_lit;               // visible flame on the equipped torch
    bool weapon_in_hand;          // the weapon actor sits on Link's Weapon_R bone
    bool weapon_blur;             // the weapon's native swing trail is playing
    uint8_t blur_length;          // the trail's native length in SWMP_BLUR_LENGTH_UNIT steps, with weapon_blur
    SwmpGearPose rune_pose;       // native Slate actor relative to Link
    uint8_t ragdoll;              // SWMP_POSE_*: which of the two poses below drives the remote Link
    SwmpRagdollBone bones[SWMP_RAGDOLL_BONES];
    SwmpRiderPose rider;
} SwmpPlayerSnapshot;

// Return the record size, or zero for an invalid or truncated record.
size_t swmp_player_snapshot_encode(uint8_t *out, size_t capacity, const SwmpPlayerSnapshot *snapshot);
size_t swmp_player_snapshot_decode(SwmpPlayerSnapshot *snapshot, const uint8_t *data, size_t size);

// Optional prefix on a host position batch. Its area comes from the host's pose in the same batch.
typedef struct {
    uint32_t time_milli;
    uint8_t weather;
    uint8_t forecast[SWMP_WEATHER_FORECAST_SLOTS];
} SwmpEnvironment;

bool swmp_environment_encode(uint8_t out[SWMP_ENVIRONMENT_SIZE], const SwmpEnvironment *environment);
bool swmp_environment_decode(SwmpEnvironment *environment, const uint8_t data[SWMP_ENVIRONMENT_SIZE]);

// Synced enemies, sent on the state channel as SWMP_MSG_ACTOR_HEALTH. Each peer keeps its own native enemies, and
// each enemy is run by one owner: the lowest peer that has it loaded. A client sends the host the enemies it owns, and
// the host sends every client its own and the clients' ones. The other peers match their copies to these entries and
// take the owner's health.
#define SWMP_ENEMY_SLOTS 32u
#define SWMP_ENEMY_STATE_SIZE 28u
#define SWMP_ENEMY_TABLE_HEADER_SIZE 11u
#define SWMP_ENEMY_KILLED_SLOTS 16u
#define SWMP_ENEMY_TABLE_MAX_SIZE \
    (SWMP_ENEMY_TABLE_HEADER_SIZE + SWMP_ENEMY_SLOTS * SWMP_ENEMY_STATE_SIZE + SWMP_ENEMY_KILLED_SLOTS * 4u)
// The host's Blood Moon timer is unknown (SwmpEnemyTable.blood_moon_milli).
#define SWMP_BLOOD_MOON_UNKNOWN UINT32_MAX

enum { SWMP_ENEMY_DEAD = 1u << 0, SWMP_ENEMY_FLAGS_KNOWN = SWMP_ENEMY_DEAD };

typedef struct {
    uint16_t id;            // assigned by the owner, nonzero; (owner, id) is unique in a table
    uint8_t owner;          // the peer that runs this enemy
    uint32_t family;        // identity of the actor family name, such as Enemy_Bokoblin
    uint32_t placement;     // the map placement's HashId, or 0 for a spawned enemy
    int32_t position_mm[3];
    int16_t yaw;            // signed turn fraction
    uint16_t health;
    uint8_t flags;
} SwmpEnemyState;

typedef struct {
    uint32_t area_id;
    // The host's Blood Moon timer in thousandths (native game-time units), or SWMP_BLOOD_MOON_UNKNOWN, and how many
    // Blood Moons the host has had this session (wrapping). A client sends the count it has caught up with.
    uint32_t blood_moon_milli;
    uint8_t blood_moons;
    uint8_t count, killed_count;
    SwmpEnemyState enemies[SWMP_ENEMY_SLOTS];
    // Part of the sender's list of open world placements killed since the last Blood Moon, nonzero. Each table carries
    // the next part, so a lost table or a late join only delays it.
    uint32_t killed[SWMP_ENEMY_KILLED_SLOTS];
} SwmpEnemyTable;

// Return the encoded size, or zero for an invalid table.
size_t swmp_enemy_table_encode(uint8_t *out, size_t capacity, const SwmpEnemyTable *table);
bool swmp_enemy_table_decode(SwmpEnemyTable *table, const uint8_t *data, size_t size);

// Synced horses, sent on the state channel as SWMP_MSG_HORSES. One game runs each horse: its rider's, or the one that
// had it first. A client sends the host the horses it runs. The host sends every client its own table and each
// client's, as it does with positions. The other games show the same horse and hold its AI.
#define SWMP_HORSE_SLOTS 8u
#define SWMP_HORSE_BONES 80u
#define SWMP_HORSE_TABLE_HEADER_SIZE 10u
#define SWMP_HORSE_STATE_SIZE 47u
#define SWMP_HORSE_TABLE_MAX_SIZE \
    (SWMP_HORSE_TABLE_HEADER_SIZE + SWMP_HORSE_SLOTS * (SWMP_HORSE_STATE_SIZE + 4u * SWMP_HORSE_BONES))
#define SWMP_HORSE_OWN_ID 0x8000u  // the ID of a player's registered horse, with that player as the origin

enum {
    SWMP_HORSE_RIDDEN = 1u << 0,
    SWMP_HORSE_REMOVED = 1u << 1,  // boarded, dead or warped away: the other games remove it
    SWMP_HORSE_WARPED = 1u << 2,   // it just appeared: a game that makes its copy now plays the effect too
    SWMP_HORSE_FLAGS_KNOWN = SWMP_HORSE_RIDDEN | SWMP_HORSE_REMOVED | SWMP_HORSE_WARPED
};

typedef struct {
    uint16_t id;            // (origin, id) names the horse for as long as the lobby lasts
    uint8_t origin;         // the peer that numbered it
    uint8_t claim;          // raised (wrapping) each time another game takes the horse over: the newest claim runs it
    uint8_t registered;     // peer + 1 of the player whose stable it is in, or 0 for a wild horse
    uint8_t flags;
    uint8_t actor, mane, saddle, reins;  // indices into the horse part lists (swmp_horse_part), 0 for none
    uint8_t state;          // its native animation state (swmp_horse_state), for hoofbeats; 0 if unknown
    uint8_t warp_amount;    // the ancient saddle's dissolve, from visible (0) to hidden (255)
    uint8_t warps;          // counts the warp's effects: odd once it disappears, even once it appears
    uint32_t placement;     // the map placement's HashId, or 0
    int32_t position_mm[3];
    uint32_t rotation;      // swmp_pack_rotation
    uint8_t health;         // 1 to 255 maps to its life, 0 is dead
    uint8_t bone_count;
    int16_t root_mm[SWMP_POSE_ROOTS][3];
    uint32_t bones[SWMP_HORSE_BONES];
} SwmpHorseState;

typedef struct {
    uint8_t peer;         // whose game runs these horses
    uint8_t count;
    uint32_t area_id;
    uint32_t sampled_ms;  // the same clock as that peer's snapshots
    SwmpHorseState horses[SWMP_HORSE_SLOTS];
} SwmpHorseTable;

// Return the encoded size, or the bytes read; zero for an invalid or truncated table.
size_t swmp_horse_table_encode(uint8_t *out, size_t capacity, const SwmpHorseTable *table);
size_t swmp_horse_table_decode(SwmpHorseTable *table, const uint8_t *data, size_t size);

// Enemy poses, sent on the state channel as SWMP_MSG_ENEMY_POSES. The game whose copy of an enemy fights its own Link
// leads that enemy and sends its place and bones. A game whose copy fights that player too holds its copy's AI and
// shows the pose, so every game sees the same swings, flinches and falls. Routed like horse tables.
#define SWMP_ENEMY_POSE_SLOTS 6u
#define SWMP_ENEMY_POSE_BONES 160u
#define SWMP_ENEMY_POSE_HEADER_SIZE 10u
#define SWMP_ENEMY_POSE_STATE_SIZE 37u
#define SWMP_ENEMY_POSE_TABLE_MAX_SIZE \
    (SWMP_ENEMY_POSE_HEADER_SIZE + SWMP_ENEMY_POSE_SLOTS * (SWMP_ENEMY_POSE_STATE_SIZE + 4u * SWMP_ENEMY_POSE_BONES))

typedef struct {
    uint16_t id;            // the owner's number for it (SwmpEnemyState.id)
    uint8_t owner;
    uint8_t flags;          // reserved, zero
    uint32_t family;
    int32_t position_mm[3];
    uint32_t rotation;      // swmp_pack_rotation
    uint8_t bone_count;
    int16_t root_mm[SWMP_POSE_ROOTS][3];
    uint32_t bones[SWMP_ENEMY_POSE_BONES];
} SwmpEnemyPose;

typedef struct {
    uint8_t peer;         // whose copies lead these enemies
    uint8_t count;
    uint32_t area_id;
    uint32_t sampled_ms;  // the same clock as that peer's snapshots
    SwmpEnemyPose enemies[SWMP_ENEMY_POSE_SLOTS];
} SwmpEnemyPoseTable;

// Return the encoded size, or the bytes read; zero for an invalid or truncated table.
size_t swmp_enemy_pose_table_encode(uint8_t *out, size_t capacity, const SwmpEnemyPoseTable *table);
size_t swmp_enemy_pose_table_decode(SwmpEnemyPoseTable *table, const uint8_t *data, size_t size);

// The native reaction a hit caused, replayed on the other peers' copies. Stasis, its release and a notice carry no
// damage: the other peers stop or release their copy, or set an unaware copy on the player
// whose own copy noticed that player.
typedef enum {
    SWMP_ENEMY_REACTION_NONE,
    SWMP_ENEMY_REACTION_SMALL,   // SmallDamage
    SWMP_ENEMY_REACTION_BLOWN,   // BlownOff
    SWMP_ENEMY_REACTION_STASIS,
    SWMP_ENEMY_REACTION_RELEASE,
    SWMP_ENEMY_REACTION_NOTICE,  // the attacker's own copy noticed the attacker
    SWMP_ENEMY_REACTION_ACTION,  // the attacker's own copy started an attack (SwmpEnemyHit.action)
    // The owner's world spawned this enemy (a Yiga ambush), so the other peers have no copy of their own.
    // SwmpEnemyHit.action names its actor.
    SWMP_ENEMY_REACTION_SPAWN,
    // The attacker knocked a weapon out of its copy's hands, or took one that was. SwmpEnemyHit.action names the weapon.
    SWMP_ENEMY_REACTION_DISARM,
    SWMP_ENEMY_REACTION_TAKEN,
    // The owner shares a dead enemy's weapon that its map placed (action: the weapon, position_mm[0]: its placement).
    SWMP_ENEMY_REACTION_PLACED,
    SWMP_ENEMY_REACTION_COUNT,
} SwmpEnemyReaction;

