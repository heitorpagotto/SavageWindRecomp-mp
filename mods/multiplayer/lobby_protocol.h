// Wire payloads for the reliable control channel.
#pragma once

#include "protocol.h"

#define SWMP_REJECT_TEXT_SIZE 96u
#define SWMP_BINDING_SIZE 16u
#define SWMP_CONTROL_MAX_SIZE (6u + SWMP_MAX_PEERS * (1u + SWMP_PLAYER_NAME_SIZE))
#define SWMP_PICKUP_SIZE 30u
#define SWMP_ENEMY_ACTION_SIZE 40u
#define SWMP_ENEMY_HIT_SIZE 63u
#define SWMP_PLAYER_HIT_SIZE 18u
#define SWMP_HORSE_HIT_SIZE 6u

typedef struct {
    uint16_t protocol;
    uint16_t mod_version[3];
    uint16_t game_version[3];
    uint8_t savage_build[20];
    uint8_t game_build[32];
    uint32_t features;
    uint32_t required_features;
} SwmpCompatibility;

typedef enum {
    SWMP_REJECT_NONE = 0,
    SWMP_REJECT_PROTOCOL,
    SWMP_REJECT_BUILD,
    SWMP_REJECT_FEATURES,
    SWMP_REJECT_FULL,
    SWMP_REJECT_INVALID
} SwmpRejectCode;

typedef enum { SWMP_PICKUP_REQUEST, SWMP_PICKUP_GRANTED, SWMP_PICKUP_DENIED } SwmpPickupResult;

enum { SWMP_PICKUP_MAX_DURABILITY = 1000000 }; // native durability units (x100)

typedef struct {
    uint64_t request;
    uint32_t model;
    uint32_t durability, modifier_flags, modifier_value;  // only on an equipment grant
    uint16_t instance;
    uint8_t owner, collector, slot, result;
} SwmpPickup;

// A client's hit on its copy of an enemy (SWMP_MSG_DAMAGE_REQUEST to the host), or one the host passes on
// (SWMP_MSG_DAMAGE_APPLIED from the host), with the health it took and the reaction it played. The enemy's owner
// applies the health. A notice also carries where the attacker's own copy is, so the other peers' copies that fight
// the attacker follow it. An action names the attack state the attacker's own copy started, and those copies play it
// too. A spawn names the actor of an enemy the owner's world spawned.
typedef struct {
    uint32_t family;
    uint16_t id, damage;
    uint8_t reaction, attacker, owner;
    int32_t position_mm[3];
    char action[SWMP_ENEMY_ACTION_SIZE];  // NUL-terminated, only on an action or a spawn
} SwmpEnemyHit;

// Damage this player did to a horse that another game runs (SWMP_MSG_HORSE_HIT, passed on by the host). That game
// takes it off the horse's life. Another player's registered horse can only be hurt with PvP.
typedef struct {
    uint8_t attacker, target;  // target: the peer whose game runs the horse
    uint8_t origin;            // the horse's (origin, id)
    uint16_t id;
    uint8_t damage;            // in the units of SwmpHorseState.health
} SwmpHorseHit;

// A PvP hit (SWMP_MSG_PLAYER_HIT): a client sends its own hit to the host, and the host sends its own and the ones
// it accepted to every client but the attacker. Damage is in quarter hearts; the position is where the hit landed.
typedef struct {
    uint8_t attacker, target, element, source;
    uint16_t damage;
    int32_t position_mm[3];
} SwmpPlayerHit;

typedef union {
    struct {
        SwmpCompatibility compatibility;
        uint8_t binding[SWMP_BINDING_SIZE];
        char name[SWMP_PLAYER_NAME_SIZE];
    } hello;
    struct {
        uint8_t local_peer;
        bool playing;
        uint32_t features;  // supported feature intersection for this connection
        char names[SWMP_MAX_PEERS][SWMP_PLAYER_NAME_SIZE];  // empty entries are unoccupied
    } welcome;
    struct {
        SwmpRejectCode code;
        char text[SWMP_REJECT_TEXT_SIZE];
    } reject;
    struct {
        uint8_t id;
        char name[SWMP_PLAYER_NAME_SIZE];
    } peer;
    struct {
        uint8_t peer;
        SwmpEquipment state;
    } equipment;
    SwmpPickup pickup;
    SwmpEnemyHit enemy_hit;
    SwmpPlayerHit player_hit;
    SwmpHorseHit horse_hit;
    uint64_t ping_token;
} SwmpControl;

bool swmp_player_name_valid(const char *name);
bool swmp_control_encode(uint8_t *out, size_t capacity, size_t *size, SwmpMessageType type, const SwmpControl *msg);
bool swmp_control_decode(SwmpControl *msg, SwmpMessageType type, const uint8_t *data, size_t size);
