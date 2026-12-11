#include "cpu.h"

#ifdef SW_MULTIPLAYER
#include "blood_moon.h"
#include "control_cells.h"
#include "framepace.h"
#include "game_place.h"
#include "game_sites.h"
#include "hle.h"
#include "items.h"
#include "kernel.h"
#include "multiplayer.h"
#include "multiplayer_assets.h"
#include "random.h"
#include "settings.h"
#include "world_environment.h"

#include <math.h>
#include <stdatomic.h>

// Per slot: native creation request, retained actor index, temporary ordinary actor link.
enum { INDEX_OFFSET = 0x10, LINK_OFFSET = 0x20, SLOT_SIZE = 0x40, PLAYBACK_SAMPLES = 8, RUNNING_FRAMES = 24 };
static const uint64_t retry_ns = UINT64_C(1000000000);
static const uint64_t request_ns = UINT64_C(10000000000);
static const uint64_t snapshot_ns = SWMP_POSITION_INTERVAL_MS * UINT64_C(1000000);
static const uint64_t playback_delay_ms = 2 * SWMP_POSITION_INTERVAL_MS + 25;
static const char placeholder_name[] = "Npc_TripMaster_00";
static const float pi = 3.14159265358979323846f;
static const float glide_bank_limit = 0.314159265f;  // 18 degrees

typedef struct {
    float position[3], pitch, yaw, roll;
    SwmpProxyAction action;
} Pose;

typedef struct {
    SwmpPlayerSnapshot snapshot;
    uint64_t play_at;
} PlaybackSample;

typedef struct {
    uint64_t generation;
    PlaybackSample samples[PLAYBACK_SAMPLES];
    unsigned count;
} RemotePlayback;

// The game calculates skinning palettes on its model workers.
typedef struct {
    uint64_t skeleton, resource;
    uint16_t count;
    int16_t source[SWMP_RAGDOLL_BONES], ancestor[SWMP_RAGDOLL_BONES];
} RagdollRig;

typedef struct {
    RagdollRig body, armor[SWMP_ARMOR_SLOTS];
    float bones[SWMP_RAGDOLL_BONES][16];
    // Bow aim turns the body bones above each spine joint. aim_chain is 1 below Spine_2, 2 from it.
    uint64_t aim_resource;
    uint8_t aim_chain[SWMP_RAGDOLL_BONES];
    int16_t aim_spine[2];
    float aim_pitch, aim_yaw, aim_pivot[2][3];
} RagdollPlayback;

static pthread_mutex_t ragdoll_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_uint ragdoll_peers, aim_peers;
static RagdollPlayback ragdolls[SWMP_MAX_PEERS];

// The weapon model builds its bones from the actor matrix of the previous presence tick, while the proxy's
// palette already has this frame's hand. The skinning hook moves the weapon's bones onto that hand.
typedef struct {
    uint64_t body, body_resource;
    RagdollRig weapon;
    float placed[16], previous[16];  // the weapon actor's matrix from this and the previous tick (column-major)
    float hand[16];  // Weapon_R from the proxy's palette in hand_frame
    uint32_t hand_frame;
} HandPlayback;

static atomic_uint hand_peers, palette_frame;
static HandPlayback hands[SWMP_MAX_PEERS];

typedef struct {
    uint64_t event;
    uint32_t id;
} EffectHandle;

typedef struct {
    uint64_t generation, deadline;
    Pose applied;
    float model_lift;
    SwmpProxyAction animation, warp_action;
    uint8_t animation_activation;
    uint64_t animation_started;
    float animation_phase, animation_blend;
    EffectHandle warp_effect;
    uint8_t armor_visible, warp_amount;
    uint8_t blur_length;  // the sender's swing trail length, SWMP_BLUR_LENGTH_UNIT steps
    bool retained, visible, proxy, has_hand, hold_weapon;
    float hand[12];  // Weapon_R relative to the actor transform of the latest skeleton pose
    RagdollRig body;
} Placeholder;

typedef struct {
    uint64_t deadline;
    unsigned gear;
    const char *animation;
    const char *effect_key;
    EffectHandle effect;
    uint8_t animation_activation, dye;
    SwmpGearPose pose;
    bool retained, visible, has_pose;
} GearActor;

typedef struct {
    uint64_t unit;
    uint32_t id;
} ItemRef;

typedef struct {
    ItemRef ref;
    uint64_t observed_at;
    uint64_t resting_at;
    float resting_pos[3];
    uint16_t instance;
    bool held, discarded, settled;
    // A Remote Bomb keeps its last pose for a moment after it detonates.
    bool bomb;
    uint64_t exploded_at, claim_held_at;  // a peer last held this bomb at claim_held_at
    // Where that peer holds it. The bomb's physics body ignores the moves that follow the carrier.
    bool claim_posed;
    float claim_pos[3];
    int16_t claim_rotation[3];
    SwmpItemPose pose;
    float last_pos[3];
    // A Cryonis pillar, and whether the native manager still lists it this update.
    bool ice, listed;
    // An arrow Link shot. PvP tests its flight from hit_from each update; hit_peers are the players it hit.
    SwmpArrow arrow;
    float hit_from[3], step[3];  // step: its last move in one update
    uint8_t hit_peers;
    bool landed;  // it came to rest (stuck or lying): it hurts nobody any more, and the owner's pickup is no hit
} LocalItem;

typedef struct {
    uint64_t deadline;
    uint32_t model;
    uint16_t instance;
    bool retained, visible, native, settled, taken;
    // A peer's Remote Bomb is a stock actor. While this player carries it, or after they
    // throw or put it down, the local physics owns its pose and the owner follows that.
    bool bomb, carried, exploded;
    // An exploded bomb still waits for the stock actor that plays its blast at blast_pos.
    bool blast;
    float blast_pos[3];
    uint64_t held_at;  // Link last held this stock bomb
    ItemRef ref;
    // A peer's fired arrow: its alias plays the arrow's flight effect, and its impact where it burst.
    SwmpArrow arrow;
    EffectHandle effect;
    // A peer's Cryonis pillar stays where it rose. Once it breaks here it is not shown again, and
    // until claim_until this player asks the owner to break the original at placed_pos.
    bool ice, broken;
    uint64_t claim_until;
    float placed_pos[3];
} RemoteItem;

// Each receiver plays its own explosion: the native damage and knockback, and a blue burst.
typedef struct {
    uint64_t deadline;
    bool requested;
} Explosion;

enum { TAKE_MATERIAL, TAKE_WEAPON, TAKE_EVENT, TAKE_DISCOVERY };
typedef struct {
    ItemRef ref;
    uint32_t model;
    uint16_t instance;
    bool collectible;
} TakeActor;

typedef struct {
    SwmpPickup pickup;
    uint64_t owner_generation;
    Pose target;
    unsigned action, argument;
} NativeTake;

// Owned by the guest menu update thread. The request address must stay fixed while the game owns it.
static Placeholder slots[SWMP_MAX_PEERS];
static RemotePlayback playback[SWMP_MAX_PEERS];
static GearActor gear_slots[SWMP_VISUAL_SLOTS][SWMP_MAX_PEERS];
static uint64_t storage, gear_storage[SWMP_VISUAL_SLOTS], lobby_generation;
static uint64_t item_storage[SWMP_ITEM_SLOTS], explosion_storage[SWMP_ITEM_SLOTS];
static RemoteItem remote_items[SWMP_MAX_PEERS][SWMP_ITEM_SLOTS];
static Explosion explosions[SWMP_MAX_PEERS][SWMP_ITEM_SLOTS];
static uint64_t local_detonated_at;
// The host's PvP option this update: players can hurt each other (update_pvp).
static bool pvp_on;
// Peers' blasts that played here. The bomb's owner reports the damage its blast did to enemies, so the damage
// enemies take here near one of these is not reported (see update_enemies).
typedef struct {
    float pos[3];
    uint64_t at;
} RemoteBlast;
static RemoteBlast remote_blasts[4];
static unsigned next_remote_blast;
// When a remote Link's creation first waited for a local event to end.
static uint64_t creation_deferred_at[SWMP_MAX_PEERS];
static const uint64_t creation_defer_ns = UINT64_C(5000000000);
static SwmpBombShape local_bomb_shape;
static LocalItem local_items[SWMP_ITEM_SLOTS];
static uint16_t next_item_instance;
// The arrow on Link's bow string this update and the last, and the ones that left it: a shot, or a cancel that
// deletes the arrow. One that gets away from Link was shot (observe_fired_arrows).
static ItemRef local_bow_arrow, last_bow_arrow;
static struct {
    ItemRef ref;
    uint64_t at;
} released_arrows[4];
static uint64_t local_pouch_at;
// The discard job can complete on a different guest thread.
static pthread_mutex_t item_lock = PTHREAD_MUTEX_INITIALIZER;
static ItemRef pending_items[SWMP_ITEM_SLOTS], equipped_items[SWMP_GEAR_SLOTS];
static unsigned pending_count;
static bool observe_drops;
// Actor actions may run on a worker. Only the menu thread calls the network
// and resumes a deferred action, using a fresh native actor link.
static TakeActor take_actors[SWMP_MAX_PEERS][SWMP_ITEM_SLOTS];
static NativeTake take_intent, pending_take;
static _Thread_local uint64_t resuming_take;
static uint64_t pickup_at;
static uint64_t local_context, local_actor;
static uint32_t local_area;
static int16_t local_yaw, local_bow_pitch;
static uint64_t local_motion_at;
static float local_motion_pos[3];
static SwmpProxyAction local_motion_state, local_motion_action;
static int16_t local_motion_yaw, local_glide_roll;
static uint64_t local_slope_at;
static float local_slope_pos[3];
static int local_slope;
static uint8_t local_jump_activation;
static bool local_jumping;
static float local_jump_frame;
static struct {
    SwmpProxyAction action;
    float frame;
    uint8_t activation;
    bool right_foot;
} local_traversal;
typedef struct {
    SwmpGearFamily family;
    bool releasing;
} ThrowState;
static ThrowState local_throw;
static SwmpProxyAction local_horse_attack;
static struct {
    SwmpProxyAction state, action;  // the native chest state and the clip it started with
} local_chest;
static uint64_t local_armor_at;
static struct {
    uint32_t model[SWMP_ARMOR_SLOTS];
    uint8_t dye[SWMP_ARMOR_SLOTS];
    uint16_t defense[SWMP_ARMOR_SLOTS];  // each worn piece's defense, which PvP damage takes off (damage_link)
    bool monster_mask;
} local_armor;

static void pvp_reset(void);

RT_ON_RESET(multiplayer_presence_reset) {
    storage = lobby_generation = 0;
    local_context = local_actor = 0;
    local_area = 0;
    local_yaw = local_bow_pitch = 0;
    local_motion_at = 0;
    local_slope_at = 0;
    local_slope = 0;
    local_jump_activation = 0;
    local_jumping = false;
    memset(&local_traversal, 0, sizeof local_traversal);
    local_throw = (ThrowState){0};
    local_horse_attack = SWMP_PROXY_IDLE;
    local_armor_at = 0;
    memset(&local_armor, 0, sizeof local_armor);
    memset(slots, 0, sizeof slots);
    memset(playback, 0, sizeof playback);
    atomic_store(&ragdoll_peers, 0);
    atomic_store(&aim_peers, 0);
    memset(ragdolls, 0, sizeof ragdolls);
    atomic_store(&hand_peers, 0);
    memset(hands, 0, sizeof hands);
    memset(gear_slots, 0, sizeof gear_slots);
    memset(gear_storage, 0, sizeof gear_storage);
    memset(item_storage, 0, sizeof item_storage);
    memset(explosion_storage, 0, sizeof explosion_storage);
    memset(remote_items, 0, sizeof remote_items);
    memset(explosions, 0, sizeof explosions);
    local_detonated_at = 0;
    memset(remote_blasts, 0, sizeof remote_blasts);
    next_remote_blast = 0;
    memset(creation_deferred_at, 0, sizeof creation_deferred_at);
    local_bomb_shape = SWMP_BOMB_NONE;
    memset(local_items, 0, sizeof local_items);
    memset(pending_items, 0, sizeof pending_items);
    memset(equipped_items, 0, sizeof equipped_items);
    pending_count = next_item_instance = 0;
    local_pouch_at = 0;
    observe_drops = false;
    memset(take_actors, 0, sizeof take_actors);
    take_intent = pending_take = (NativeTake){0};
    pickup_at = 0;
    pvp_reset();
}

static bool guest_range(uint64_t addr, size_t size) {
    return addr >= GUEST_LO && addr < GUEST_HI && size <= GUEST_HI - addr;
}

static uint64_t call(Cpu *source, uint64_t fn, uint64_t arg0, uint64_t arg1, uint64_t arg2) {
    Cpu cpu = *source;
    cpu.x[0] = arg0;
    cpu.x[1] = arg1;
    cpu.x[2] = arg2;
    guest_call(&cpu, fn);
    return cpu.x[0];
}

static uint64_t resolve(Cpu *cpu, uint64_t addr) {
    uint64_t actor = call(cpu, g_site.actor_index_resolve, addr + INDEX_OFFSET, addr + LINK_OFFSET, 0);
    return guest_range(actor, 0x7c) && LD64(addr + LINK_OFFSET + 8) == actor ? actor : 0;
}

static void release_actor(Cpu *cpu, uint64_t addr, bool retained) {
    if (retained) {
        uint64_t actor = resolve(cpu, addr);
        if (actor) call(cpu, g_site.mp_presence_delete, actor, 2, 0);
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
    }
    call(cpu, g_site.mp_presence_release, addr, 0, 0);
}

static uint64_t actor_slots_alloc(void) {
    uint64_t addr = (uintptr_t)hle_alloc(SWMP_MAX_PEERS * SLOT_SIZE);
    if (!addr) return 0;
    memset((void *)(uintptr_t)addr, 0, SWMP_MAX_PEERS * SLOT_SIZE);
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++)
        ST32(addr + peer * SLOT_SIZE + INDEX_OFFSET + 8, UINT32_MAX);
    return addr;
}

static const SwmpArmorAsset *find_armor(SwmpArmorSlot part, uint32_t id) {
    const SwmpArmorCatalog *catalog = swmp_romfs_armor_catalog();
    if (!catalog || !id) return NULL;
    for (unsigned i = 0; i < catalog->model_count; i++) {
        const SwmpArmorAsset *asset = &catalog->models[i];
        if (asset->id == id && asset->slot == part && asset->ready) return asset;
    }
    return NULL;
}

// Peers whose bone palettes the skinning hook edits (ragdoll or bow aim).
static unsigned posed_peers(void) {
    return atomic_load(&ragdoll_peers) | atomic_load(&aim_peers);
}

static void clear_hand(uint8_t peer) {
    if (!(atomic_load(&hand_peers) & (1u << peer))) return;
    pthread_mutex_lock(&ragdoll_lock);
    atomic_fetch_and(&hand_peers, ~(1u << peer));
    hands[peer] = (HandPlayback){0};
    pthread_mutex_unlock(&ragdoll_lock);
}

static void retire_gear(Cpu *cpu, uint8_t peer, unsigned kind, uint64_t retry_at) {
    GearActor *slot = &gear_slots[kind][peer];
    if (kind == SWMP_GEAR_WEAPON) clear_hand(peer);
    if (kind >= SWMP_FIRST_ARMOR_SLOT && (posed_peers() & (1u << peer))) {
        pthread_mutex_lock(&ragdoll_lock);
        ragdolls[peer].armor[kind - SWMP_FIRST_ARMOR_SLOT] = (RagdollRig){0};
        pthread_mutex_unlock(&ragdoll_lock);
    }
    release_actor(cpu, gear_storage[kind] + peer * SLOT_SIZE, slot->retained);
    const SwmpArmorAsset *armor = kind >= SWMP_FIRST_ARMOR_SLOT ? find_armor(kind - SWMP_FIRST_ARMOR_SLOT, slot->gear) : NULL;
    const SwmpGearModel *equipment = kind < SWMP_GEAR_SLOTS ? swmp_romfs_gear_model(slot->gear) : NULL;
    const char *label = armor ? armor->model : equipment ? equipment->name :
        kind >= SWMP_GEAR_SLOTS && kind < SWMP_FIRST_ARMOR_SLOT ? swmp_gear_assets[slot->gear].label : "equipment";
    LOG("[multiplayer] remote %s %s for peer %u\n", label,
        slot->visible ? "removed" : "request retired", peer);
    *slot = (GearActor){.deadline = retry_at};
}

static void clear_ragdoll(uint8_t peer) {
    if (!(atomic_load(&ragdoll_peers) & (1u << peer))) return;
    pthread_mutex_lock(&ragdoll_lock);
    atomic_fetch_and(&ragdoll_peers, ~(1u << peer));
    ragdolls[peer] = (RagdollPlayback){0};
    pthread_mutex_unlock(&ragdoll_lock);
}

static void clear_aim(uint8_t peer) {
    if (!(atomic_load(&aim_peers) & (1u << peer))) return;
    pthread_mutex_lock(&ragdoll_lock);
    atomic_fetch_and(&aim_peers, ~(1u << peer));
    if (!(atomic_load(&ragdoll_peers) & (1u << peer))) ragdolls[peer] = (RagdollPlayback){0};
    pthread_mutex_unlock(&ragdoll_lock);
}

static void retire(Cpu *cpu, uint8_t peer, uint64_t now, const char *reason) {
    Placeholder *slot = &slots[peer];
    clear_ragdoll(peer);
    clear_aim(peer);
    clear_hand(peer);
    for (unsigned kind = 0; kind < SWMP_VISUAL_SLOTS; kind++)
        if (gear_slots[kind][peer].gear) retire_gear(cpu, peer, kind, now + retry_ns);
    release_actor(cpu, storage + peer * SLOT_SIZE, slot->retained);
    LOG("[multiplayer] %s %s for peer %u (%s)\n", slot->proxy ? "remote Link" : "placeholder",
        slot->visible ? "removed" : "request retired", peer, reason);
    // Native deletion runs asynchronously. Give its job time before using this placement again.
    *slot = (Placeholder){.deadline = now + retry_ns};
}

static uint64_t spawn_context(void) {
    if (!guest_range(g_site.mp_presence_context, 8)) return 0;
    uint64_t owner = LD64(g_site.mp_presence_context);
    if (!guest_range(owner, 0x30)) return 0;
    uint64_t context = LD64(owner + 0x28);
    return guest_range(context, 8) ? context : 0;
}

// Native actors stayed active on both peers at 60 m and were culled at 92 m.
// Spawn inside the observed range and leave room for movement before retiring.
static const float spawn_radius = 50.0f, retain_radius = 60.0f;
static const float name_radius = 5.0f;

static bool valid_position(const float pos[3]) {
    return fabsf(pos[0]) <= 5000 && fabsf(pos[1]) <= 2000 && fabsf(pos[2]) <= 4000;
}

static bool heap_object(uint64_t addr, uint64_t heap_size, size_t size) {
    return !(addr & 7) && addr >= HEAP_BASE && heap_size >= size && addr - HEAP_BASE <= heap_size - size;
}

static RagdollRig model_rig(uint64_t actor, uint64_t heap_size, unsigned max_bones);

static RagdollRig ragdoll_rig(uint64_t actor, uint64_t heap_size) {
    return model_rig(actor, heap_size, SWMP_RAGDOLL_BONES);
}

// The skeleton of an actor's first model, with at most max_bones bones.
static RagdollRig model_rig(uint64_t actor, uint64_t heap_size, unsigned max_bones) {
    if (!heap_object(actor, heap_size, 0x4e8)) return (RagdollRig){0};
    // The actor model's first model entry is the body or the armor piece.
    uint64_t model = LD64(actor + 0x4e0);
    if (!heap_object(model, heap_size, 0x48)) return (RagdollRig){0};
    uint64_t list = LD64(model + 0x40);
    uint64_t entry = heap_object(list, heap_size, 8) ? LD64(list) : 0;
    uint64_t object = heap_object(entry, heap_size, 8) ? LD64(entry) : 0;
    uint64_t skeleton = heap_object(object, heap_size, 0x120) ? LD64(object + 0x118) : 0;
    if (!heap_object(skeleton, heap_size, 0x52)) return (RagdollRig){0};
    uint64_t resource = LD64(skeleton);
    unsigned count = LD16(skeleton + 0x50);
    if (!count || count > max_bones || !guest_range(resource, 0x42) ||
        LD32(resource) != 0x4c4b5346 || LD16(resource + 0x3c) != count) return (RagdollRig){0};
    return (RagdollRig){.skeleton = skeleton, .resource = resource, .count = count};
}

static const char *ragdoll_bone_name(uint64_t bones, unsigned i);

enum { WEAPON_R_BONE = 50, HEAD_BONE = 53 };

// World matrix of one bone of Link's skeleton from its latest pose (column-major 4x4).
static const float *bone_matrix(uint64_t actor, uint64_t heap_size, unsigned index, const char *name) {
    RagdollRig rig = ragdoll_rig(actor, heap_size);
    if (rig.count != SWMP_RAGDOLL_BONES) return NULL;
    uint64_t bones = LD64(rig.resource + 0x18);
    uint64_t world = LD64(rig.skeleton + 0x20);
    if (!guest_range(bones, rig.count * 0x50) || strcmp(ragdoll_bone_name(bones, index), name) ||
        !heap_object(world, heap_size, rig.count * 64)) return NULL;
    return (const float *)(uintptr_t)(world + index * 64);
}

// While a swing trail plays, the 1.9.0 player keeps the handle of the Blur_Default event it emitted on the
// weapon's ELink user. The event's id changes once the player ends the trail. Right after the emit the
// player sets the trail's length at event+0x100, which depends on the swing.
static bool weapon_blur(uint64_t player, uint64_t heap_size, uint8_t *length) {
    *length = 0;
    if (strcmp(g_game_version, "1.9.0") || !heap_object(player, heap_size, 0x790)) return false;
    uint64_t event = LD64(player + 0x780);
    if (!heap_object(event, heap_size, 0x198) || LD32(event + 0x20) != LD32(player + 0x788)) return false;
    float value;
    memcpy(&value, (const void *)(uintptr_t)(event + 0x100), sizeof value);
    if (value > 0 && value < 1) {
        long steps = lroundf(value / SWMP_BLUR_LENGTH_UNIT);
        *length = (uint8_t)(steps < 1 ? 1 : steps > (long)SWMP_BLUR_LENGTH_MAX ? SWMP_BLUR_LENGTH_MAX : steps);
    }
    return true;
}

static bool weapon_in_hand(uint64_t actor, uint64_t item, uint64_t heap_size) {
    const float *hand = bone_matrix(actor, heap_size, WEAPON_R_BONE, "Weapon_R");
    if (!hand) return false;
    const float *placed = (const float *)(uintptr_t)(item + 0x398);
    for (unsigned row = 0; row < 3; row++)
        for (unsigned column = 0; column < 4; column++)
            if (!(fabsf(placed[row * 4 + column] - hand[column * 4 + row]) < (column == 3 ? 0.005f : 0.01f)))
                return false;
    return true;
}

static void sample_ragdoll(uint64_t actor, uint64_t heap_size, SwmpPlayerSnapshot *sample) {
    if (!g_site.mp_ragdoll_palette || strcmp(g_game_version, "1.9.0") ||
        !heap_object(actor, heap_size, 0x580)) return;
    uint64_t physics = LD64(actor + 0x578);
    uint64_t ragdoll = heap_object(physics, heap_size, 0x98) ? LD64(physics + 0x90) : 0;
    // The native ragdoll controller uses bit 4 while physics drives the model.
    if (!heap_object(ragdoll, heap_size, 0xc4) || !(LD32(ragdoll + 0xc0) & 0x10)) return;
    RagdollRig rig = ragdoll_rig(actor, heap_size);
    if (rig.count != SWMP_RAGDOLL_BONES) return;
    uint64_t world = LD64(rig.skeleton + 0x20);
    if (!heap_object(world, heap_size, rig.count * 64)) return;

    for (unsigned bone = 0; bone < rig.count; bone++) {
        float matrix[16];
        memcpy(matrix, (const void *)(uintptr_t)(world + 64 * bone), sizeof matrix);
        for (unsigned column = 0; column < 4; column++) {
            for (unsigned row = 0; row < 3; row++) {
                float value = matrix[column * 4 + row];
                float limit = SWMP_RAGDOLL_BASIS_LIMIT;
                if (column == 3) {
                    value = value * 1000 - sample->position_mm[row];
                    limit = SWMP_RAGDOLL_OFFSET_LIMIT_MM;
                } else {
                    value *= SWMP_RAGDOLL_BASIS_SCALE;
                }
                if (!(fabsf(value) <= limit)) return;
                sample->bones[bone].matrix[column * 3 + row] = (int16_t)lroundf(value);
            }
        }
    }
    sample->ragdoll = SWMP_POSE_RAGDOLL;
}

static bool same_item(ItemRef a, ItemRef b) { return a.unit == b.unit && a.id == b.id; }

static ItemRef item_ref(uint64_t actor, uint64_t heap_size) {
    if (!heap_object(actor, heap_size, 0x7c) || LD8(actor + 0x64) == 3 || (LD32(actor + 0x78) & 1))
        return (ItemRef){0};
    // The native actor index identifies the process unit and its allocation ID.
    return (ItemRef){LD64(actor + 0x68), LD32(actor + 0x60)};
}

// The name of an active actor, or NULL.
static const char *actor_name(uint64_t actor, uint64_t heap_size) {
    if (!heap_object(actor, heap_size, 0x7c) || LD8(actor + 0x64) != 1 || (LD32(actor + 0x78) & 1)) return NULL;
    uint64_t name = LD64(actor + 0x10);
    return guest_range(name, 48) && memchr((const void *)(uintptr_t)name, 0, 48) ? (const char *)(uintptr_t)name : NULL;
}

enum { POUCH_FIRST_INDEX = 0xa0, POUCH_SLOT_SIZE = 0x128 };

static uint64_t pouch_container(uint64_t actor, uint64_t heap_size) {
    if (!g_site.mp_material_manager || !heap_object(actor, heap_size, 0x90)) return 0;
    uint64_t manager = LD64(g_site.mp_material_manager);
    if (!heap_object(manager, heap_size, 0x318)) return 0;
    uint64_t attached = LD64(actor + 0x88);
    uint64_t unit = LD64(manager + 0x300);
    if (!heap_object(unit, heap_size, 0x50) || LD64(unit + 0x48) != attached ||
        LD32(unit + 0x40) != LD32(manager + 0x308)) return 0;
    uint64_t container = LD64(manager + 0x310);
    return heap_object(container, heap_size, POUCH_FIRST_INDEX + SWMP_HELD_MATERIAL_LIMIT * POUCH_SLOT_SIZE) ? container : 0;
}

static uint64_t animation_controller(uint64_t actor, uint64_t heap_size) {
    // The generic actor owns its AS controller. It becomes available after the model is loaded.
    if (!heap_object(actor, heap_size, 0x568)) return 0;
    uint64_t controller = LD64(actor + 0x560);
    return heap_object(controller, heap_size, 0xe0) ? controller : 0;
}

static bool action_named(uint64_t name, const char *expected) {
    size_t size = strlen(expected) + 1;
    return guest_range(name, size) && !memcmp((const void *)(uintptr_t)name, expected, size);
}

static const char *animation_state(Cpu *cpu, uint64_t controller, unsigned layer, unsigned slot) {
    uint64_t string = call(cpu, g_site.mp_anim_current, controller, layer, slot);
    if (!guest_range(string, 16)) return "";
    uint64_t name = LD64(string + 8);
    if (!guest_range(name, 64)) return "";
    const char *state = (const char *)(uintptr_t)name;
    return memchr(state, 0, 64) ? state : "";
}

static const char *const bow_animation_names[SWMP_BOW_ANIM_COUNT] = {
    [SWMP_BOW_ANIM_HOLD] = "Hold",
    [SWMP_BOW_ANIM_EQUIPPED] = "Equiped",
    [SWMP_BOW_ANIM_DRAW] = "Draw",
    [SWMP_BOW_ANIM_SHOOT] = "Shoot",
    [SWMP_BOW_ANIM_NEUTRAL] = "Null",
    [SWMP_BOW_ANIM_CAMERA_PAUSE] = "SelfCameraPause",
};

static SwmpBowAnimation sample_bow_animation(Cpu *cpu, uint64_t bow, uint64_t heap_size) {
    uint64_t controller = g_site.mp_anim_current ? animation_controller(bow, heap_size) : 0;
    if (!controller) return SWMP_BOW_ANIM_NONE;
    const char *state = animation_state(cpu, controller, 0, 0);
    for (unsigned i = SWMP_BOW_ANIM_HOLD; i < SWMP_BOW_ANIM_COUNT; i++)
        if (!strcmp(state, bow_animation_names[i])) return i;
    return SWMP_BOW_ANIM_NONE;
}

static const char *const shield_animation_names[SWMP_SHIELD_ANIM_COUNT] = {
    [SWMP_SHIELD_ANIM_OFF] = "Off",
    [SWMP_SHIELD_ANIM_ON] = "On",
    [SWMP_SHIELD_ANIM_EQUIP_ON] = "WeaponEquipOn",
    [SWMP_SHIELD_ANIM_EQUIP_OFF] = "WeaponEquipOff",
    [SWMP_SHIELD_ANIM_TRANSFORM] = "Transform",
    [SWMP_SHIELD_ANIM_FOLD] = "FoldTransform",
};

static SwmpShieldAnimation sample_shield_animation(Cpu *cpu, uint64_t shield, uint64_t heap_size) {
    uint64_t controller = g_site.mp_anim_current ? animation_controller(shield, heap_size) : 0;
    if (!controller) return SWMP_SHIELD_ANIM_NONE;
    const char *state = animation_state(cpu, controller, 0, 0);
    for (unsigned i = SWMP_SHIELD_ANIM_OFF; i < SWMP_SHIELD_ANIM_COUNT; i++)
        if (!strcmp(state, shield_animation_names[i])) return i;
    return SWMP_SHIELD_ANIM_NONE;
}

static uint64_t animation_track(uint64_t controller, uint64_t heap_size) {
    uint64_t layer = LD64(controller + 0x08);
    if (!heap_object(layer, heap_size, 0xd8)) return 0;
    uint64_t slot = LD64(layer + 0xd0);
    if (!heap_object(slot, heap_size, 0x50)) return 0;
    uint64_t track = LD64(slot + 0x48);
    return heap_object(track, heap_size, 0x34) ? track : 0;
}

static const char *animation_clip(uint64_t track, uint64_t heap_size) {
    if (!track) return NULL;
    // In 1.9.0 this track owns the skeletal animation player and its BFRES clip.
    uint64_t player = LD64(track + 0x20);
    if (!heap_object(player, heap_size, 0x60)) return NULL;
    uint64_t clip = LD64(player + 0x58);
    if (!heap_object(clip, heap_size, 0x18) || LD32(clip) != 0x414b5346) return NULL; // FSKA
    uint64_t name = LD64(clip + 0x10);
    if (!heap_object(name & ~UINT64_C(7), heap_size, 8)) return NULL;
    uint16_t length = LD16(name);
    if (!length || length >= 64 ||
        !heap_object(name & ~UINT64_C(7), heap_size, (name & 7) + 3 + length) || LD8(name + 2 + length))
        return NULL;
    return (const char *)(uintptr_t)(name + 2);
}

static bool track_frame(uint64_t track, float *frame, float *duration) {
    if (!track) return false;
    memcpy(frame, (const void *)(uintptr_t)(track + 0x28), sizeof *frame);
    memcpy(duration, (const void *)(uintptr_t)(track + 0x30), sizeof *duration);
    return *duration > 0 && *duration < 1600 && *frame >= 0 && *frame <= *duration;
}

static bool animation_frame(uint64_t controller, uint64_t heap_size, float *frame, float *duration) {
    return track_frame(animation_track(controller, heap_size), frame, duration);
}

static bool running_action(SwmpProxyAction action) {
    return action == SWMP_PROXY_RUN || action == SWMP_PROXY_DASH ||
        (action >= SWMP_PROXY_RUN_UP && action <= SWMP_PROXY_DASH_DOWN);
}

static bool horse_loop(SwmpHorseGait gait) {
    return (gait > SWMP_HORSE_NONE && gait < SWMP_HORSE_JUMP) || gait == SWMP_HORSE_RODEO;
}

static bool swim_loop(SwmpProxyAction action) {
    return action == SWMP_PROXY_SWIM_WAIT || action == SWMP_PROXY_SWIM_MOVE ||
        (action >= SWMP_PROXY_SWIM_FAST && action <= SWMP_PROXY_SWIM_LOCK_RIGHT);
}

static bool looping_action(SwmpProxyAction action) {
    return running_action(action) || swim_loop(action) ||
        (action >= SWMP_PROXY_HORSE_WALK && action <= SWMP_PROXY_HORSE_BACK) ||
        action == SWMP_PROXY_HORSE_RODEO ||
        action == SWMP_PROXY_AXE_CHARGE_READY || action == SWMP_PROXY_SPEAR_CHARGE_READY ||
        action == SWMP_PROXY_SWORD_CHARGE_READY || action == SWMP_PROXY_SWORD_CHARGE_READY_LEFT ||
        action == SWMP_PROXY_KATANA_CHARGE_READY || action == SWMP_PROXY_FAN_CHARGE_READY ||
        action == SWMP_PROXY_BOW_WALK || action == SWMP_PROXY_BOW_RUN ||
        (action >= SWMP_PROXY_LOCKON_WALK_FORWARD && action <= SWMP_PROXY_LOCKON_WALK_RIGHT) ||
        (action >= SWMP_PROXY_COOK_GOOD_WAIT && action <= SWMP_PROXY_COOK_BAD_WAIT);
}

static bool sword_or_spear_attack(SwmpProxyAction action) {
    return (action >= SWMP_PROXY_SWORD_SWING && action <= SWMP_PROXY_SWORD_FINISH) ||
        (action >= SWMP_PROXY_SPEAR_THRUST && action <= SWMP_PROXY_SPEAR_CHAIN_4) ||
        (action >= SWMP_PROXY_SWORD_CHARGE_READY && action <= SWMP_PROXY_SPEAR_CHARGE_FINISH) ||
        action == SWMP_PROXY_SPEAR_CHARGE_TIRED ||
        (action >= SWMP_PROXY_CLUB_SWING && action <= SWMP_PROXY_SPEAR_FINISH_ADVANCE);
}

static bool large_sword_charge(SwmpProxyAction action) {
    return action == SWMP_PROXY_AXE_SPIN || action == SWMP_PROXY_AXE_CHARGE_TIRED ||
        (action >= SWMP_PROXY_KATANA_CHARGE_START && action <= SWMP_PROXY_FAN_CHARGE);
}

static bool grounded_melee(SwmpProxyAction action) {
    return sword_or_spear_attack(action) || large_sword_charge(action) ||
        (action >= SWMP_PROXY_AXE_SWING && action <= SWMP_PROXY_AXE_SPIN) ||
        action == SWMP_PROXY_AXE_CHARGE_READY || action == SWMP_PROXY_AXE_CHARGED_SPIN;
}

// Lengths of the standalone proxy clips. Match the sender's base track before using its phase.
static unsigned equipment_sync_frames(SwmpProxyAction action) {
    static const uint8_t frames[SWMP_PROXY_ACTION_COUNT] = {
        [SWMP_PROXY_SWORD_SWING] = 21, [SWMP_PROXY_SWORD_CHAIN_2] = 20,
        [SWMP_PROXY_SWORD_CHAIN_3] = 20, [SWMP_PROXY_SWORD_FINISH] = 33,
        [SWMP_PROXY_CLUB_SWING] = 21, [SWMP_PROXY_CLUB_CHAIN_2] = 20,
        [SWMP_PROXY_CLUB_CHAIN_3] = 20, [SWMP_PROXY_CLUB_FINISH] = 36,
        [SWMP_PROXY_SWORD_CHARGE_START] = 36, [SWMP_PROXY_SWORD_CHARGE_START_LEFT] = 36,
        [SWMP_PROXY_SWORD_CHARGE_START_CHAIN_3] = 36, [SWMP_PROXY_SWORD_CHARGE_READY] = 48,
        [SWMP_PROXY_SWORD_CHARGE_READY_LEFT] = 48, [SWMP_PROXY_SWORD_CHARGE] = 37,
        [SWMP_PROXY_SWORD_CHARGE_LEFT] = 37, [SWMP_PROXY_SWORD_CHARGE_TIRED] = 66,
        [SWMP_PROXY_AXE_SWING] = 60, [SWMP_PROXY_AXE_FINISH] = 60, [SWMP_PROXY_AXE_SPIN] = 45,
        [SWMP_PROXY_AXE_CHARGED_SPIN] = 60, [SWMP_PROXY_AXE_CHARGE_TIRED] = 75,
        [SWMP_PROXY_KATANA_CHARGE_START] = 40, [SWMP_PROXY_KATANA_CHARGE_READY] = 48,
        [SWMP_PROXY_KATANA_CHARGE] = 48, [SWMP_PROXY_FAN_CHARGE_START] = 40,
        [SWMP_PROXY_FAN_CHARGE_READY] = 48, [SWMP_PROXY_FAN_CHARGE] = 18,
        [SWMP_PROXY_SPEAR_CHARGE_TIRED] = 60,
        [SWMP_PROXY_AXE_CHARGE_READY] = 12, [SWMP_PROXY_SPEAR_CHARGE_READY] = 48,
        [SWMP_PROXY_SPEAR_THRUST] = 21, [SWMP_PROXY_SPEAR_CHAIN_2] = 21,
        [SWMP_PROXY_SPEAR_CHAIN_3] = 21, [SWMP_PROXY_SPEAR_CHAIN_4] = 21,
        [SWMP_PROXY_SPEAR_FINISH] = 41, [SWMP_PROXY_SPEAR_CHARGE] = 42,
        [SWMP_PROXY_SPEAR_CHARGE_START] = 30, [SWMP_PROXY_SPEAR_CHARGE_START_CHAIN] = 30,
        [SWMP_PROXY_SPEAR_CHARGE_START_FINISH] = 30, [SWMP_PROXY_SPEAR_CHARGE_THRUST] = 21,
        [SWMP_PROXY_SPEAR_CHARGE_RUSH_THRUST] = 21,
        [SWMP_PROXY_SPEAR_CHARGE_FINISH] = 41, [SWMP_PROXY_SURF_ATTACK] = 53,
        [SWMP_PROXY_SWORD_SWING_ADVANCE] = 21, [SWMP_PROXY_SWORD_CHAIN_2_ADVANCE] = 20,
        [SWMP_PROXY_SWORD_CHAIN_3_ADVANCE] = 20, [SWMP_PROXY_SWORD_FINISH_ADVANCE] = 33,
        [SWMP_PROXY_CLUB_SWING_ADVANCE] = 21, [SWMP_PROXY_CLUB_CHAIN_2_ADVANCE] = 20,
        [SWMP_PROXY_CLUB_CHAIN_3_ADVANCE] = 20, [SWMP_PROXY_CLUB_FINISH_ADVANCE] = 36,
        [SWMP_PROXY_SPEAR_THRUST_ADVANCE] = 21, [SWMP_PROXY_SPEAR_CHAIN_ADVANCE] = 21,
        [SWMP_PROXY_SPEAR_FINISH_ADVANCE] = 41,
        [SWMP_PROXY_LOCKON_WALK_FORWARD] = 24, [SWMP_PROXY_LOCKON_WALK_BACK] = 24,
        [SWMP_PROXY_LOCKON_WALK_LEFT] = 24, [SWMP_PROXY_LOCKON_WALK_RIGHT] = 24,
        [SWMP_PROXY_BOW_WALK] = 24, [SWMP_PROXY_BOW_RUN] = 24,
        [SWMP_PROXY_SWIM_WAIT] = 30, [SWMP_PROXY_SWIM_MOVE] = 40, [SWMP_PROXY_SWIM_DASH] = 60,
        [SWMP_PROXY_SWIM_FAST] = 40, [SWMP_PROXY_SWIM_SLOW_LEFT] = 40, [SWMP_PROXY_SWIM_SLOW_RIGHT] = 40,
        [SWMP_PROXY_SWIM_FAST_LEFT] = 40, [SWMP_PROXY_SWIM_FAST_RIGHT] = 40,
        [SWMP_PROXY_SWIM_LOCK_FORWARD] = 24, [SWMP_PROXY_SWIM_LOCK_BACK] = 24,
        [SWMP_PROXY_SWIM_LOCK_LEFT] = 24, [SWMP_PROXY_SWIM_LOCK_RIGHT] = 24,
        [SWMP_PROXY_CLIMB_JUMP] = 38, [SWMP_PROXY_CLIMB_JUMP_RIGHT] = 38,
        [SWMP_PROXY_CLIMB_JUMP_LEFT] = 38, [SWMP_PROXY_CLIMB_JUMP_UP_RIGHT] = 38,
        [SWMP_PROXY_CLIMB_JUMP_UP_LEFT] = 38,
        [SWMP_PROXY_SHRINE_EXIT] = 165,
        [SWMP_PROXY_COOK_GOOD] = 183, [SWMP_PROXY_COOK_GREAT] = 183, [SWMP_PROXY_COOK_BAD] = 208,
        [SWMP_PROXY_COOK_GOOD_WAIT] = 60, [SWMP_PROXY_COOK_GREAT_WAIT] = 12, [SWMP_PROXY_COOK_BAD_WAIT] = 60,
        [SWMP_PROXY_CAMP_SIT] = 60, [SWMP_PROXY_CAMP_STAND] = 60,
    };
    return (unsigned)action < SWMP_PROXY_ACTION_COUNT ? frames[action] : 0;
}

static float horse_clip_duration(SwmpHorseGait gait) {
    if (gait == SWMP_HORSE_WAIT) return 300.0f;
    if (gait == SWMP_HORSE_JUMP) return 50.0f;
    if (gait == SWMP_HORSE_REAR) return 60.0f;
    return 24.0f;
}

static uint8_t interpolate_phase(uint8_t a, uint8_t b, float t, bool loop) {
    float delta = b - a;
    if (!loop) return (uint8_t)lroundf(a + t * delta);
    float phase = (a - 1) + t * remainderf(delta, 254.0f);
    return 1 + (uint8_t)lroundf(fmodf(phase + 254.0f, 254.0f));
}

static void sample_running_phase(uint64_t actor, uint64_t heap_size, SwmpPlayerSnapshot *sample) {
    uint64_t controller = animation_controller(actor, heap_size);
    float frame, duration;
    // The native Move blend can expose a short transition track before the 24-frame gait.
    if (controller && animation_frame(controller, heap_size, &frame, &duration) && duration == RUNNING_FRAMES) {
        sample->animation_activation = 1;
        sample->animation_phase = 1 + (uint8_t)lroundf(frame * (254.0f / duration));
    }
}

static void sample_jump_phase(uint64_t controller, uint64_t heap_size, SwmpPlayerSnapshot *sample) {
    // The 1.9.0 standing Jump uses a single ten-frame track in the base slot.
    float frame, duration;
    if (!animation_frame(controller, heap_size, &frame, &duration) || duration != 10.0f) frame = -1.0f;
    if (!local_jumping || (frame >= 0 && frame + 0.5f < local_jump_frame))
        if (!++local_jump_activation) ++local_jump_activation;
    if (frame >= 0 || !local_jumping) local_jump_frame = frame;
    local_jumping = true;
    sample->animation_activation = local_jump_activation;
    if (frame >= 0) sample->animation_phase = 1 + (uint8_t)lroundf(frame * 25.4f);
}

static SwmpProxyAction sample_traversal_phase(uint64_t controller, uint64_t heap_size,
                                              SwmpProxyAction action, SwmpPlayerSnapshot *sample) {
    static const uint8_t durations[SWMP_PROXY_ACTION_COUNT] = {
        [SWMP_PROXY_LADDER_READY] = 6, [SWMP_PROXY_LADDER_WAIT] = 48, [SWMP_PROXY_LADDER_UP] = 8,
        [SWMP_PROXY_LADDER_UP_END] = 32, [SWMP_PROXY_LADDER_DOWN_START] = 41, [SWMP_PROXY_LADDER_DOWN] = 12,
        [SWMP_PROXY_LADDER_DOWN_END] = 9, [SWMP_PROXY_LADDER_JUMP] = 34, [SWMP_PROXY_LADDER_LAND] = 14,
        [SWMP_PROXY_POLE_MOUNT] = 24, [SWMP_PROXY_POLE_HOLD] = 48, [SWMP_PROXY_WARP_DEPART] = 96,
        [SWMP_PROXY_CLIMB_MANTLE] = 24, [SWMP_PROXY_WATER_DIVE] = 30,
        [SWMP_PROXY_WATER_SURFACE] = 24, [SWMP_PROXY_SWIM_JUMP] = 30,
        [SWMP_PROXY_STAMINA_OUT_START] = 20, [SWMP_PROXY_STAMINA_OUT_END] = 70,
        [SWMP_PROXY_CLIMB_SLIP] = 30, [SWMP_PROXY_CLIMB_SLIP_FALL] = 18,
        [SWMP_PROXY_HORSE_SWORD_RIGHT] = 24, [SWMP_PROXY_HORSE_SWORD_LEFT] = 24,
        [SWMP_PROXY_HORSE_LSWORD_RIGHT] = 36, [SWMP_PROXY_HORSE_LSWORD_LEFT] = 36,
        [SWMP_PROXY_HORSE_SPEAR_RIGHT] = 24, [SWMP_PROXY_HORSE_SPEAR_LEFT] = 24,
        // The Slate and the stowed gear follow the sender's cast, so the body keeps its frame.
        [SWMP_PROXY_RUNE_CAST] = 31, [SWMP_PROXY_RUNE_CAST_LEFT] = 31, [SWMP_PROXY_RUNE_CAST_RIGHT] = 31,
        [SWMP_PROXY_RUNE_CAST_BACK] = 31, [SWMP_PROXY_RUNE_CAST_RIGHT_HAND] = 31,
        [SWMP_PROXY_RUNE_CAST_RIGHT_HAND_BACK] = 31, [SWMP_PROXY_RUNE_CAST_RIGHT_HAND_BACK_RIGHT] = 31,
        [SWMP_PROXY_CHEST_OPEN] = 44, [SWMP_PROXY_CHEST_OPEN_SLATE] = 44, [SWMP_PROXY_CHEST_KICK] = 44,
        [SWMP_PROXY_CHEST_KICK_HURT] = 65, [SWMP_PROXY_CHEST_OPEN_CROUCH_LEFT] = 44,
        [SWMP_PROXY_CHEST_OPEN_CROUCH_RIGHT] = 44, [SWMP_PROXY_CHEST_OPEN_SLATE_CROUCH_LEFT] = 44,
        [SWMP_PROXY_CHEST_OPEN_SLATE_CROUCH_RIGHT] = 44, [SWMP_PROXY_CHEST_PUNCH_HURT_CROUCH_LEFT] = 62,
        [SWMP_PROXY_CHEST_PUNCH_HURT_CROUCH_RIGHT] = 62,
    };
    unsigned frames = equipment_sync_frames(action);
    if (!frames) frames = durations[action];
    if (!frames) {
        local_traversal.action = action;
        return action;
    }
    uint64_t track = animation_track(controller, heap_size);
    // These attacks share native states and lengths. The base clip selects the proxy variant.
    bool melee = sword_or_spear_attack(action) || large_sword_charge(action);
    bool lockon_walk = action >= SWMP_PROXY_LOCKON_WALK_FORWARD && action <= SWMP_PROXY_LOCKON_WALK_RIGHT;
    SwmpProxyAction clip = (melee || lockon_walk) ?
        swmp_proxy_action_clip(lockon_walk ? SWMP_PROXY_LOCKON_WALK_FORWARD : action, animation_clip(track, heap_size)) :
        SWMP_PROXY_IDLE;
    if (clip != SWMP_PROXY_IDLE) {
        action = clip;
        frames = equipment_sync_frames(action);
    }
    bool changed = local_traversal.action != action;
    local_traversal.action = action;
    float frame, duration;
    // Equal-length melee clips can still be different attacks. The short surf cut uses the 53-frame clip.
    bool has_frame = (!melee || clip != SWMP_PROXY_IDLE) && track_frame(track, &frame, &duration) &&
        (duration == frames || (action == SWMP_PROXY_SURF_ATTACK && duration == 38.0f));
    bool restarted = !changed && has_frame && !looping_action(action) && frame + 0.5f < local_traversal.frame;
    if (changed || restarted || (has_frame && local_traversal.frame < 0)) {
        if (!++local_traversal.activation) ++local_traversal.activation;
        if (action == SWMP_PROXY_LADDER_UP)
            local_traversal.right_foot = restarted && !local_traversal.right_foot;
    }
    if (has_frame || changed) local_traversal.frame = has_frame ? frame : -1;
    sample->animation_activation = local_traversal.activation;
    if (has_frame) {
        float phase_frames = action == SWMP_PROXY_SURF_ATTACK ? frames : duration;
        sample->animation_phase = 1 + (uint8_t)lroundf(frame * (254.0f / phase_frames));
    }
    if (action == SWMP_PROXY_LADDER_UP && local_traversal.right_foot) return SWMP_PROXY_LADDER_UP_RIGHT;
    return action;
}

static bool sample_gear_pose(uint64_t item, const float pos[3], int16_t facing, SwmpGearPose *pose);

static SwmpHorseGait rider_gait(const char *state) {
    if (!strcmp(state, "HorseWait")) return SWMP_HORSE_WAIT;
    if (!strcmp(state, "HorseRun_Gear1")) return SWMP_HORSE_WALK;
    if (!strcmp(state, "HorseRun_Gear2")) return SWMP_HORSE_TROT;
    if (!strcmp(state, "HorseRun_Gear3")) return SWMP_HORSE_CANTER;
    if (!strcmp(state, "HorseRun_Gear4")) return SWMP_HORSE_GALLOP;
    if (!strcmp(state, "HorseRun_Back")) return SWMP_HORSE_BACK;
    if (!strncmp(state, "Horse_Jump_Gear_", 16)) return SWMP_HORSE_JUMP;
    if (!strcmp(state, "Horse_Courbette")) return SWMP_HORSE_REAR;
    if (!strncmp(state, "Horse_Rodeo", 11)) return SWMP_HORSE_RODEO;
    return SWMP_HORSE_NONE;
}

static SwmpProxyAction sample_horse_rider(Cpu *cpu, uint64_t actor, uint64_t controller, uint64_t heap_size, const char *base,
                                          const char *upper, SwmpGearFamily family, const float pos[3],
                                          SwmpPlayerSnapshot *sample) {
    SwmpHorseGait rider = rider_gait(base);
    bool mounted = rider || !strcmp(base, "HorseRun") || !strncmp(base, "AimHorseLower", 13) ||
        !strcmp(base, "CutHorseRide") || !strcmp(base, "CutChargeHorseRide") ||
        !strcmp(base, "CutChargeWaitHorseRide") || !strncmp(base, "Link_Horse_Move_", 16);
    // While riding in 1.9.0, the native attachment points back to the horse actor.
    uint64_t horse = mounted && heap_object(actor, heap_size, 0x88) ? LD64(actor + 0x80) : 0;
    if (!heap_object(horse, heap_size, 0x3c8) || LD8(horse + 0x64) != 1 || (LD32(horse + 0x78) & 1)) goto unavailable;
    uint64_t name = LD64(horse + 0x10);
    if (!guest_range(name, 32) || memcmp((const void *)(uintptr_t)name, "GameRomHorse", 12) ||
        !sample_gear_pose(horse, pos, sample->rotation[1], &sample->horse_pose)) goto unavailable;

    uint64_t horse_controller = animation_controller(horse, heap_size);
    SwmpHorseGait animal = horse_controller ? swmp_horse_gait(animation_state(cpu, horse_controller, 0, 0)) :
        SWMP_HORSE_NONE;
    SwmpHorseGait gait = rider ? rider : animal ? animal : SWMP_HORSE_WAIT;
    sample->horse_gait = gait;
    float frame, duration, gait_duration = horse_clip_duration(gait);
    if (horse_controller && animation_frame(horse_controller, heap_size, &frame, &duration) && duration == gait_duration)
        sample->horse_phase = 1 + (uint8_t)lroundf(frame * (254.0f / duration));

    const char *lower = animation_state(cpu, controller, 0, 1);
    SwmpProxyAction action = swmp_horse_rider_action(gait, base, lower, upper, family, false);
    bool attacking = action >= SWMP_PROXY_HORSE_SWORD_RIGHT && action <= SWMP_PROXY_HORSE_SPEAR_LEFT;
    if (attacking) {
        bool left = local_horse_attack == SWMP_PROXY_HORSE_SWORD_LEFT ||
            local_horse_attack == SWMP_PROXY_HORSE_LSWORD_LEFT || local_horse_attack == SWMP_PROXY_HORSE_SPEAR_LEFT;
        double eye[3], target[3], angle, pitch;
        if (local_horse_attack == SWMP_PROXY_IDLE && control_cell_camera_angles(eye, target, &angle, &pitch))
            left = sin(angle * (pi / 180.0) - sample->rotation[1] * (pi / 32768.0)) > 0.1;
        if (left) action = swmp_horse_rider_action(gait, base, lower, upper, family, true);
    }
    local_horse_attack = attacking ? action : SWMP_PROXY_IDLE;
    if (action >= SWMP_PROXY_HORSE_WAIT && action <= SWMP_PROXY_HORSE_RODEO &&
        animation_frame(controller, heap_size, &frame, &duration) && duration == gait_duration) {
        sample->animation_activation = 1;
        sample->animation_phase = 1 + (uint8_t)lroundf(frame * (254.0f / duration));
        if (!sample->horse_phase) sample->horse_phase = sample->animation_phase;
    }
    return action;
unavailable:
    local_horse_attack = SWMP_PROXY_IDLE;
    return SWMP_PROXY_IDLE;
}

static SwmpProxyAction sample_action(Cpu *cpu, uint64_t actor, uint64_t heap_size, SwmpGearSet gear,
                                     const SwmpGearPose *weapon_pose, const SwmpGearPose *bow_pose,
                                     bool shield_raised, unsigned pouch_count, const float pos[3], uint64_t now,
                                     SwmpPlayerSnapshot *sample) {
    uint64_t controller = g_site.mp_anim_current ? animation_controller(actor, heap_size) : 0;
    if (!controller) {
        local_jumping = false;
        local_throw = (ThrowState){0};
        return SWMP_PROXY_IDLE;
    }
    const char *state = animation_state(cpu, controller, 0, 0);
    if (!strcmp(state, "Jump") && !strcmp(g_game_version, "1.9.0"))
        sample_jump_phase(controller, heap_size, sample);
    else
        local_jumping = false;
    SwmpGearFamily family = swmp_gear_family(gear.id[SWMP_GEAR_WEAPON]);
    bool releasing = !strcmp(state, "WeaponThrow");
    bool charging = !strcmp(state, "WeaponThrowCharge");
    // The equipment actor detaches early in the release. Keep its animation family
    // until the base state changes, including when the throw starts with an empty slot.
    if (!releasing || (!local_throw.releasing && family)) local_throw.family = family;
    local_throw.releasing = releasing;
    float clip_duration = 0;
    bool putting = !strcmp(state, "GrabPut");
    if ((releasing || charging || putting || !strcmp(state, "WeaponEquipOn") || !strcmp(state, "SwimWait") ||
         !strcmp(state, "StaminaOut") || !strcmp(state, "ClimbSlip") || !strcmp(state, "CutCharge") ||
         !strcmp(state, "CutChargeF") || !strcmp(state, "CutChargeLswordSpin")) &&
        !strcmp(g_game_version, "1.9.0")) {
        float frame, duration;
        if (animation_frame(controller, heap_size, &frame, &duration)) clip_duration = duration;
    }
    if (releasing || charging || !strcmp(state, "WeaponThrowCatch")) {
        SwmpProxyAction action = swmp_proxy_throw_action(state, local_throw.family, clip_duration);
        if (action != SWMP_PROXY_IDLE) return action;
    }
    // Whistles, bow actions and boomerang catches can play over a locomotion state.
    bool can_catch = (family == SWMP_GEAR_FAMILY_SWORD || family == SWMP_GEAR_FAMILY_LSWORD) &&
        !strcmp(state, "WaitAttention");
    bool surfing = !strcmp(state, "SurfingSlide") || !strcmp(state, "SurfingAir") || !strcmp(state, "SurfingJump");
    if (surfing && !strcmp(animation_state(cpu, controller, 0, 1), "CutShieldRide"))
        return SWMP_PROXY_SURF_ATTACK;
    const char *upper = animation_state(cpu, controller, 1, 1);
    if (!strcmp(g_game_version, "1.9.0")) {
        SwmpProxyAction mounted = sample_horse_rider(cpu, actor, controller, heap_size, state, upper, family, pos, sample);
        if (mounted != SWMP_PROXY_IDLE) return mounted;
    }
    // The bomb leaves Link's hands early in the throw and put. Keep its shape until those states end.
    SwmpBombShape held_bomb = swmp_bomb_shape(actor_name(LD64(actor + 0x88), heap_size));
    if (held_bomb) local_bomb_shape = held_bomb;
    else if (strcmp(state, "GrabThrow") && strcmp(state, "GrabPut") && strcmp(state, "GrabStand"))
        local_bomb_shape = SWMP_BOMB_NONE;
    if (!strcmp(state, "ItemBombStart") || !strcmp(upper, "ItemBombStart")) local_detonated_at = now;
    SwmpProxyAction bomb_action = swmp_proxy_bomb_action(state, upper, local_bomb_shape);
    if (bomb_action != SWMP_PROXY_IDLE) return bomb_action;
    if (pouch_count && !strcmp(upper, "GrabPouchUpper")) {
        local_pouch_at = now;
        sample->held_materials = pouch_count;
        return swmp_proxy_sample_action(state, "", (SwmpGearSet){0}, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0);
    }
    if (putting && (pouch_count || (local_pouch_at && now - local_pouch_at < retry_ns))) {
        local_pouch_at = now;
        return clip_duration == 30.0f ? SWMP_PROXY_TOSS_MATERIALS : SWMP_PROXY_PUT_MATERIALS;
    }
    if (can_catch && !strcmp(upper, "WeaponThrowCatch")) {
        return swmp_proxy_throw_action(upper, family, 0);
    }
    if (!strcmp(g_game_version, "1.9.0")) {
        SwmpProxyAction slide = swmp_proxy_slide_action(state,
            animation_clip(animation_track(controller, heap_size), heap_size));
        if (slide != SWMP_PROXY_IDLE) return slide;
    }
    SwmpProxyAction action = swmp_proxy_sample_action(state, upper, gear, weapon_pose, bow_pose,
                                                      shield_raised, sample->bow_animation, clip_duration);
    // The glide lean and the cast direction are blends in one native state. The base clip is the strongest.
    // A crouched chest opening plays its own clip in the same state.
    bool chest = action >= SWMP_PROXY_CHEST_OPEN && action <= SWMP_PROXY_CHEST_KICK_HURT;
    SwmpProxyAction chest_state = action;
    if ((action == SWMP_PROXY_GLIDE || action == SWMP_PROXY_RUNE_CAST || chest) && !strcmp(g_game_version, "1.9.0")) {
        SwmpProxyAction variant = swmp_proxy_action_clip(action,
            animation_clip(animation_track(controller, heap_size), heap_size));
        // After the chest clip the state stays and its base clip becomes the wait (Squat_Wait_Foot* or
        // Nml_Wait_LookD). Keep the clip this state started with, so a crouched Link does not stand up.
        if (chest && variant == SWMP_PROXY_IDLE && local_chest.state == chest_state) variant = local_chest.action;
        if (variant != SWMP_PROXY_IDLE) action = variant;
    }
    local_chest.state = chest ? chest_state : SWMP_PROXY_IDLE;
    local_chest.action = chest ? action : SWMP_PROXY_IDLE;
    // A chest's event first turns a crouched Link toward it (DemoTurn with a Squat clip). Keep him crouched.
    if (action == SWMP_PROXY_IDLE && !strcmp(state, "DemoTurn") && !strcmp(g_game_version, "1.9.0")) {
        const char *clip = animation_clip(animation_track(controller, heap_size), heap_size);
        if (clip && strstr(clip, "Squat")) action = SWMP_PROXY_CROUCH_IDLE;
    }
    // The post-attack battle stance and its return share these states with the drawn idle.
    if ((!strcmp(state, "WaitAttention") || !strcmp(state, "Wait")) && !strcmp(g_game_version, "1.9.0"))
        action = swmp_proxy_battle_action(action, animation_clip(animation_track(controller, heap_size), heap_size),
                                          family);
    if (action >= SWMP_PROXY_COOK_GOOD && action <= SWMP_PROXY_COOK_BAD) {
        float frame, duration;
        if (animation_frame(controller, heap_size, &frame, &duration) &&
            duration < equipment_sync_frames(action))
            action += SWMP_PROXY_COOK_GOOD_WAIT - SWMP_PROXY_COOK_GOOD;
    }
    return action;
}

static float motion_right(float dx, float dz) {
    // The actor's local X axis points to Link's left.
    float yaw = local_yaw * (pi / 32768.0f);
    return sinf(yaw) * dz - cosf(yaw) * dx;
}

static unsigned climb_direction(float side, float up) {
    return (lroundf(atan2f(up, side) * (4 / pi)) + 8) % 8;
}

static SwmpProxyAction sample_climb_jump(const float pos[3], uint64_t now) {
    static const SwmpProxyAction directions[] = {
        SWMP_PROXY_CLIMB_JUMP_RIGHT, SWMP_PROXY_CLIMB_JUMP_UP_RIGHT, SWMP_PROXY_CLIMB_JUMP,
        SWMP_PROXY_CLIMB_JUMP_UP_LEFT, SWMP_PROXY_CLIMB_JUMP_LEFT,
    };
    if (!local_motion_at || local_motion_state != SWMP_PROXY_CLIMB_JUMP) {
        local_motion_at = now;
        memcpy(local_motion_pos, pos, sizeof local_motion_pos);
        local_motion_state = SWMP_PROXY_CLIMB_JUMP;
        local_motion_action = SWMP_PROXY_CLIMB_WAIT;
    } else if (local_motion_action == SWMP_PROXY_CLIMB_WAIT) {
        float right = motion_right(pos[0] - local_motion_pos[0], pos[2] - local_motion_pos[2]);
        float up = fmaxf(pos[1] - local_motion_pos[1], 0);
        float distance = hypotf(right, up);
        uint64_t elapsed = now - local_motion_at;
        // Wait for launch motion before starting the one-shot clip, then hold it until the native state changes.
        if (distance >= 0.06f && distance < 1.0f && elapsed <= UINT64_C(300000000))
            local_motion_action = directions[climb_direction(right, up)];
        else if (elapsed >= UINT64_C(100000000))
            local_motion_action = SWMP_PROXY_CLIMB_JUMP;
    }
    return local_motion_action;
}

static SwmpProxyAction sample_step(const float pos[3], uint64_t now, SwmpProxyAction state) {
    static const SwmpProxyAction landings[] = {
        [0] = SWMP_PROXY_STEP_LAND,
        [SWMP_PROXY_STEP_LEFT - SWMP_PROXY_STEP] = SWMP_PROXY_STEP_LAND_LEFT,
        [SWMP_PROXY_STEP_RIGHT - SWMP_PROXY_STEP] = SWMP_PROXY_STEP_LAND_RIGHT,
        [SWMP_PROXY_STEP_FORWARD - SWMP_PROXY_STEP] = SWMP_PROXY_STEP_LAND_FORWARD,
        [SWMP_PROXY_STEP_BACK - SWMP_PROXY_STEP] = SWMP_PROXY_STEP_LAND_BACK,
    };
    if (state == SWMP_PROXY_STEP_LAND) {
        if (!local_motion_at || (local_motion_state != SWMP_PROXY_STEP && local_motion_state != SWMP_PROXY_STEP_LAND) ||
            local_motion_action == SWMP_PROXY_IDLE)
            local_motion_action = SWMP_PROXY_STEP;
        local_motion_state = SWMP_PROXY_STEP_LAND;
        return landings[local_motion_action - SWMP_PROXY_STEP];
    }
    if (!local_motion_at || local_motion_state != SWMP_PROXY_STEP) {
        local_motion_at = now;
        memcpy(local_motion_pos, pos, sizeof local_motion_pos);
        local_motion_yaw = local_yaw;
        local_motion_state = SWMP_PROXY_STEP;
        local_motion_action = SWMP_PROXY_IDLE;
    } else if (local_motion_action == SWMP_PROXY_IDLE) {
        float dx = pos[0] - local_motion_pos[0], dz = pos[2] - local_motion_pos[2];
        float distance = hypotf(dx, dz);
        uint64_t elapsed = now - local_motion_at;
        // A moving step covers about 18 cm in one 30 FPS update. Wait for launch motion,
        // then hold the direction through landing even when Link stops moving.
        if (distance >= 0.06f && distance < 1.0f && elapsed <= 2 * snapshot_ns) {
            float yaw = local_motion_yaw * (pi / 32768.0f);
            float forward = sinf(yaw) * dx + cosf(yaw) * dz;
            float right = sinf(yaw) * dz - cosf(yaw) * dx;
            if (fabsf(right) > fabsf(forward))
                local_motion_action = right > 0 ? SWMP_PROXY_STEP_RIGHT : SWMP_PROXY_STEP_LEFT;
            else
                local_motion_action = forward > 0 ? SWMP_PROXY_STEP_FORWARD : SWMP_PROXY_STEP_BACK;
        } else if (elapsed >= snapshot_ns) {
            local_motion_action = SWMP_PROXY_STEP;
        }
    }
    return local_motion_action;
}

static float motion_turn_rate(float seconds) {
    return remainderf((local_yaw - local_motion_yaw) * (pi / 32768.0f), 2 * pi) / seconds;
}

static SwmpProxyAction swim_motion(float speed, float turn) {
    SwmpProxyAction previous = local_motion_action;
    bool fast = previous == SWMP_PROXY_SWIM_FAST || previous == SWMP_PROXY_SWIM_FAST_LEFT ||
        previous == SWMP_PROXY_SWIM_FAST_RIGHT;
    bool left = previous == SWMP_PROXY_SWIM_SLOW_LEFT || previous == SWMP_PROXY_SWIM_FAST_LEFT;
    bool right = previous == SWMP_PROXY_SWIM_SLOW_RIGHT || previous == SWMP_PROXY_SWIM_FAST_RIGHT;
    // Full forward strokes reach about 1.9 m/s. Positive yaw turns to Link's left.
    fast = speed >= (fast ? 1.15f : 1.30f);
    if (turn >= (left ? 16 : 30) * (pi / 180))
        return fast ? SWMP_PROXY_SWIM_FAST_LEFT : SWMP_PROXY_SWIM_SLOW_LEFT;
    if (turn <= -(right ? 16 : 30) * (pi / 180))
        return fast ? SWMP_PROXY_SWIM_FAST_RIGHT : SWMP_PROXY_SWIM_SLOW_RIGHT;
    return fast ? SWMP_PROXY_SWIM_FAST : SWMP_PROXY_SWIM_MOVE;
}

static SwmpProxyAction lock_direction(float dx, float dz, const SwmpProxyAction actions[4]) {
    float yaw = local_yaw * (pi / 32768.0f);
    float forward = sinf(yaw) * dx + cosf(yaw) * dz;
    float right = motion_right(dx, dz);
    bool sideways = local_motion_action == actions[2] || local_motion_action == actions[3];
    // Keep the previous axis near a diagonal, while still selecting the current sign.
    if (fabsf(right) > fabsf(forward) * (sideways ? 0.8f : 1.25f))
        return actions[right > 0 ? 3 : 2];
    return actions[forward >= 0 ? 0 : 1];
}

static SwmpProxyAction sample_motion(const float pos[3], uint64_t now, SwmpProxyAction state) {
    static const SwmpProxyAction directions[] = {
        SWMP_PROXY_CLIMB_RIGHT, SWMP_PROXY_CLIMB_UP_RIGHT, SWMP_PROXY_CLIMB_MOVE, SWMP_PROXY_CLIMB_UP_LEFT,
        SWMP_PROXY_CLIMB_LEFT, SWMP_PROXY_CLIMB_DOWN_LEFT, SWMP_PROXY_CLIMB_DOWN, SWMP_PROXY_CLIMB_DOWN_RIGHT,
    };
    static const SwmpProxyAction swim_lock[] = {
        SWMP_PROXY_SWIM_LOCK_FORWARD, SWMP_PROXY_SWIM_LOCK_BACK, SWMP_PROXY_SWIM_LOCK_LEFT, SWMP_PROXY_SWIM_LOCK_RIGHT,
    };
    static const SwmpProxyAction shield_walk[] = {
        SWMP_PROXY_SHIELD_WALK_FORWARD, SWMP_PROXY_SHIELD_WALK_BACK,
        SWMP_PROXY_SHIELD_WALK_LEFT, SWMP_PROXY_SHIELD_WALK_RIGHT,
    };
    static const SwmpProxyAction sword_guard_walk[] = {
        SWMP_PROXY_SWORD_GUARD_WALK_FORWARD, SWMP_PROXY_SWORD_GUARD_WALK_BACK,
        SWMP_PROXY_SWORD_GUARD_WALK_LEFT, SWMP_PROXY_SWORD_GUARD_WALK_RIGHT,
    };
    static const SwmpProxyAction lockon_walk[] = {
        SWMP_PROXY_LOCKON_WALK_FORWARD, SWMP_PROXY_LOCKON_WALK_BACK,
        SWMP_PROXY_LOCKON_WALK_LEFT, SWMP_PROXY_LOCKON_WALK_RIGHT,
    };
    static const SwmpProxyAction scope_walk[] = {
        SWMP_PROXY_SCOPE_WALK_FORWARD, SWMP_PROXY_SCOPE_WALK_BACK,
        SWMP_PROXY_SCOPE_WALK_LEFT, SWMP_PROXY_SCOPE_WALK_RIGHT,
    };
    if (state != local_motion_state) local_motion_at = 0;
    uint64_t elapsed = now - local_motion_at;
    if (local_motion_at && elapsed < UINT64_C(100000000)) return local_motion_action;

    SwmpProxyAction action = state == SWMP_PROXY_CLIMB_MOVE ? SWMP_PROXY_CLIMB_WAIT : state;
    if (state == SWMP_PROXY_SWIM_LOCK_FORWARD) action = SWMP_PROXY_SWIM_WAIT;
    if (state == SWMP_PROXY_SHIELD_WALK_FORWARD) action = SWMP_PROXY_SHIELD_GUARD;
    if (state == SWMP_PROXY_SWORD_GUARD_WALK_FORWARD) action = SWMP_PROXY_SWORD_GUARD;
    if (local_motion_at && elapsed <= UINT64_C(300000000)) {
        float dx = pos[0] - local_motion_pos[0], dz = pos[2] - local_motion_pos[2];
        float seconds = elapsed * 1e-9f;
        float speed = hypotf(dx, dz) / seconds;
        if (state == SWMP_PROXY_CLIMB_MOVE) {
            float right = motion_right(dx, dz);
            float up = pos[1] - local_motion_pos[1];
            float climb_speed = hypotf(right, up) / seconds;
            if (climb_speed >= 0.1f && climb_speed < 10.0f && speed < 10.0f)
                action = directions[climb_direction(right, up)];
        } else if (state == SWMP_PROXY_SWIM_MOVE) {
            if (speed < 4.0f) action = swim_motion(speed, motion_turn_rate(seconds));
        } else if (state == SWMP_PROXY_SWIM_LOCK_FORWARD) {
            if (speed >= 0.1f && speed < 4.0f) action = lock_direction(dx, dz, swim_lock);
        } else if (state == SWMP_PROXY_SHIELD_WALK_FORWARD || state == SWMP_PROXY_SWORD_GUARD_WALK_FORWARD) {
            if (speed >= 0.1f && speed < 10.0f)
                action = lock_direction(dx, dz, state == SWMP_PROXY_SHIELD_WALK_FORWARD ? shield_walk : sword_guard_walk);
        } else if (state == SWMP_PROXY_LOCKON_WALK_FORWARD || state == SWMP_PROXY_SCOPE_WALK_FORWARD) {
            if (speed >= 0.1f && speed < 10.0f)
                action = lock_direction(dx, dz, state == SWMP_PROXY_SCOPE_WALK_FORWARD ? scope_walk : lockon_walk);
        } else if (speed < 10.0f) {
            // The native Move state blends walking, running and sprinting. Lower exit thresholds avoid flicker.
            if (speed >= (local_motion_action == SWMP_PROXY_DASH ? 5.7f : 6.2f)) action = SWMP_PROXY_DASH;
            else if (speed >= (local_motion_action == SWMP_PROXY_WALK ? 3.4f : 2.9f)) action = SWMP_PROXY_RUN;
        }
    }
    local_motion_at = now;
    memcpy(local_motion_pos, pos, sizeof local_motion_pos);
    local_motion_state = state;
    local_motion_yaw = local_yaw;
    return local_motion_action = action;
}

static SwmpProxyAction sample_slope(const float pos[3], uint64_t now, SwmpProxyAction gait) {
    uint64_t elapsed = now - local_slope_at;
    if (!local_slope_at || elapsed > UINT64_C(300000000)) {
        local_slope = 0;
    } else if (elapsed < UINT64_C(100000000)) {
        return swmp_proxy_slope_action(gait, local_slope);
    } else {
        float run = hypotf(pos[0] - local_slope_pos[0], pos[2] - local_slope_pos[2]);
        float rise = pos[1] - local_slope_pos[1];
        // Enter the slope clips at about 18 degrees and leave them below 12 to avoid flicker over bumps.
        if (run >= 0.05f && run < 3.0f) {
            float grade = rise / run, leave = 0.21f, enter = 0.32f;
            bool keep = (local_slope > 0 && grade >= leave) || (local_slope < 0 && grade <= -leave);
            if (!keep) local_slope = grade >= enter ? 1 : grade <= -enter ? -1 : 0;
        }
    }
    local_slope_at = now;
    memcpy(local_slope_pos, pos, sizeof local_slope_pos);
    return swmp_proxy_slope_action(gait, local_slope);
}

static bool sample_facing(uint64_t actor, uint64_t heap_size, const float pos[3]) {
    if (!heap_object(actor, heap_size, 0x3c8)) return false;
    float matrix[12];
    memcpy(matrix, (const void *)(uintptr_t)(actor + 0x398), sizeof matrix);
    // Confirm the published actor transform belongs to the current player placement.
    for (unsigned i = 0; i < 3; i++)
        if (!(fabsf(matrix[3 + 4 * i] - pos[i]) < 2.0f)) return false;
    float x = matrix[2], z = matrix[10], length_sq = x * x + z * z;
    if (!(length_sq > 0.5f && length_sq < 1.5f)) return false;
    long turn = lround(atan2((double)x, (double)z) * (32768.0 / pi));
    local_yaw = (int16_t)(turn == 32768 ? -32768 : turn);
    return true;
}

static int16_t quantize_turn(float angle) {
    long turn = lroundf(remainderf(angle, 2 * pi) * (32768.0f / pi));
    return (int16_t)(turn == 32768 ? -32768 : turn);
}

static void matrix_turns(const float a[12], float yaw, int16_t rotation[3]) {
    // The receiver reconstructs the matrix in Y-X-Z order.
    float horizontal = hypotf(a[2], a[10]);
    rotation[0] = quantize_turn(atan2f(-a[6], horizontal));
    rotation[1] = quantize_turn((horizontal > 1e-4f ? atan2f(a[2], a[10]) : atan2f(-a[8], a[0])) - yaw);
    rotation[2] = horizontal > 1e-4f ? quantize_turn(atan2f(a[4], a[5])) : 0;
}

static bool glide_action(SwmpProxyAction action) {
    return action == SWMP_PROXY_GLIDE || (action >= SWMP_PROXY_GLIDE_LEFT && action <= SWMP_PROXY_GLIDE_BACK);
}

static float clamp_glide_bank(float roll) {
    return fminf(glide_bank_limit, fmaxf(-glide_bank_limit, roll));
}

// The bank a remote Link shows in a glide clip: all of it in the straight glide and the forward and back leans,
// half in a side lean, whose clip already tilts him that way.
static float glide_bank(SwmpProxyAction action, float roll) {
    roll = clamp_glide_bank(roll);
    return action == SWMP_PROXY_GLIDE_LEFT || action == SWMP_PROXY_GLIDE_RIGHT ? roll * 0.5f : roll;
}

static int16_t sample_glide_bank(const float pos[3], uint64_t now) {
    if (local_motion_state != SWMP_PROXY_GLIDE) local_motion_at = 0;
    uint64_t elapsed = now - local_motion_at;
    if (local_motion_at && elapsed < snapshot_ns) return local_glide_roll;

    float roll = 0;
    if (local_motion_at && elapsed <= UINT64_C(250000000) &&
        hypotf(pos[0] - local_motion_pos[0], pos[2] - local_motion_pos[2]) < 3.0f) {
        // The native root stays upright. Positive yaw turns left, so lean the left side down.
        roll = -0.7f * motion_turn_rate(elapsed * 1e-9f);
    }
    local_motion_at = now;
    local_motion_state = SWMP_PROXY_GLIDE;
    local_motion_yaw = local_yaw;
    memcpy(local_motion_pos, pos, sizeof local_motion_pos);
    return local_glide_roll = quantize_turn(clamp_glide_bank(roll));
}

static bool sample_gear_pose(uint64_t item, const float pos[3], int16_t facing, SwmpGearPose *pose) {
    float a[12];
    memcpy(a, (const void *)(uintptr_t)(item + 0x398), sizeof a);
    for (unsigned i = 0; i < 12; i++)
        if (!isfinite(a[i])) return false;
    float forward = a[2] * a[2] + a[6] * a[6] + a[10] * a[10];
    if (!(forward > 0.5f && forward < 1.5f)) return false;

    float yaw = facing * (pi / 32768.0f), c = cosf(yaw), s = sinf(yaw);
    float dx = a[3] - pos[0], dy = a[7] - pos[1], dz = a[11] - pos[2];
    float offset[3] = {c * dx - s * dz, dy, s * dx + c * dz};
    for (unsigned i = 0; i < 3; i++)
        if (fabsf(offset[i]) > SWMP_GEAR_OFFSET_LIMIT_MM / 1000.0f) return false;
    for (unsigned i = 0; i < 3; i++) pose->offset_mm[i] = (int16_t)lroundf(1000 * offset[i]);
    matrix_turns(a, yaw, pose->rotation);
    return true;
}

static SwmpGearSet sample_gear(Cpu *cpu, uint64_t actor, uint64_t heap_size, const float pos[3],
                               SwmpPlayerSnapshot *sample, uint64_t *bow, uint64_t *shield, bool *shield_raised,
                               ItemRef equipped[SWMP_GEAR_SLOTS]) {
    SwmpGearSet gear = {0};
    if (!g_site.player_equipment) return gear;
    // The equipment getter uses the same category ordering as the equipped-item drop path.
    static const uint8_t categories[SWMP_GEAR_SLOTS] = {
        [SWMP_GEAR_WEAPON] = 0, [SWMP_GEAR_SHIELD] = 1, [SWMP_GEAR_BOW] = 2,
    };
    for (unsigned slot = 0; slot < SWMP_GEAR_SLOTS; slot++) {
        uint64_t item = call(cpu, g_site.player_equipment, actor, categories[slot], 0);
        if (!heap_object(item, heap_size, 0x3c8) || LD8(item + 0x64) != 1 || (LD32(item + 0x78) & 1)) continue;
        equipped[slot] = item_ref(item, heap_size);
        uint64_t name = LD64(item + 0x10);
        if (guest_range(name, 48) && memchr((const void *)(uintptr_t)name, 0, 48))
            gear.id[slot] = swmp_gear_identity(slot, (const char *)(uintptr_t)name);
        if (!gear.id[slot] && slot != SWMP_GEAR_SHIELD) continue;
        SwmpGearPose pose;
        if (!sample_gear_pose(item, pos, sample->rotation[1], &pose)) continue;
        // Lock-on alone leaves the shield stowed. A raised shield is in front of Link.
        if (slot == SWMP_GEAR_SHIELD) *shield_raised = pose.offset_mm[2] >= 175;
        if (!gear.id[slot]) continue;
        // Native attachment copies the hand bone, so a held weapon matches it exactly.
        if (slot == SWMP_GEAR_WEAPON) {
            sample->weapon_in_hand = weapon_in_hand(actor, item, heap_size);
            sample->weapon_blur = weapon_blur(actor, heap_size, &sample->blur_length);
        }
        sample->gear_pose[slot] = pose;
        sample->flags |= swmp_gear_pose_flag(slot);
        if (gear.id[slot] == SWMP_GEAR_ID(SWORD, 43) && g_site.mp_torch_chemical_slot) {
            uint64_t table = LD64(item);
            uint64_t entry = table + g_site.mp_torch_chemical_slot;
            if (guest_range(entry, 8)) {
                uint64_t getter = LD64(entry);
                uint64_t chemical = guest_range(getter, 4) ? call(cpu, getter, item, 0, 0) : 0;
                // Native chemical state 3 is fire, checked by the weapon's burnout path.
                sample->torch_lit = heap_object(chemical, heap_size, 0xc1) && LD8(chemical + 0xc0) == 3;
            }
        }
        if (slot == SWMP_GEAR_BOW) *bow = item;
        if (slot == SWMP_GEAR_SHIELD) {
            const SwmpGearModel *model = swmp_romfs_gear_model(gear.id[slot]);
            if (model && model->animated) *shield = item;
        }
    }
    return gear;
}

// The Bokoblin, Moblin, Lizalfos, Lynel and Majora's masks: enemies look at Link and do not fight him.
static bool monster_mask(const char *name) {
    static const char *const masks[] = {
        "Armor_022_Head", "Armor_045_Head", "Armor_055_Head", "Armor_056_Head", "Armor_172_Head",
    };
    for (unsigned i = 0; i < sizeof masks / sizeof *masks; i++)
        if (!strcmp(name, masks[i])) return true;
    return false;
}

static void sample_armor(Cpu *cpu, uint64_t actor, uint64_t heap_size, uint64_t now, SwmpGearSet *gear) {
    const SwmpArmorCatalog *catalog = swmp_romfs_armor_catalog();
    // These are the native retained head, upper and lower armor indices in 1.9.0.
    const uint64_t first_index = 0x23f0;
    if (!catalog || !g_site.actor_index_resolve || strcmp(g_game_version, "1.9.0") ||
        !heap_object(actor, heap_size, first_index + 0x10 * SWMP_ARMOR_SLOTS)) return;
    if (!local_armor_at || now - local_armor_at >= snapshot_ns) {
        Cpu scratch = *cpu;
        scratch.sp -= 0x40;
        uint64_t link = scratch.sp + 0x10;
        local_armor_at = now;
        for (unsigned part = 0; part < SWMP_ARMOR_SLOTS; part++) {
            uint64_t index = actor + first_index + 0x10 * part;
            memset((void *)(uintptr_t)link, 0, 0x18);
            uint64_t item = call(&scratch, g_site.actor_index_resolve, index, link, 0);
            if (heap_object(item, heap_size, 0x7c) && LD64(link + 8) == item && LD8(item + 0x64) == 1 &&
                !(LD32(item + 0x78) & 1)) {
                uint64_t name = LD64(item + 0x10);
                if (guest_range(name, 48) && memchr((const void *)(uintptr_t)name, 0, 48)) {
                    local_armor.model[part] = swmp_armor_identity(catalog, part, (const char *)(uintptr_t)name);
                    local_armor.defense[part] = (uint16_t)swmp_armor_defense(catalog, part, (const char *)(uintptr_t)name);
                    if (!part) local_armor.monster_mask = monster_mask((const char *)(uintptr_t)name);
                    uint32_t dye = local_armor.model[part] && g_site.mp_armor_dye ?
                        (uint32_t)call(&scratch, g_site.mp_armor_dye, link, 0, 0) : 0;
                    local_armor.dye[part] = dye <= SWMP_ARMOR_DYE_MAX ? dye : 0;
                }
            }
            call(&scratch, g_site.actor_link_release, link, 0, 0);
        }
    }
    memcpy(gear->armor, local_armor.model, sizeof gear->armor);
    memcpy(gear->armor_dye, local_armor.dye, sizeof gear->armor_dye);
}

static bool bow_holds_arrow(SwmpProxyAction action) {
    return action == SWMP_PROXY_BOW_RELOAD || action == SWMP_PROXY_BOW_AIM ||
        action == SWMP_PROXY_BOW_WALK_AIM ||
        action == SWMP_PROXY_HORSE_BOW_LOAD || action == SWMP_PROXY_HORSE_BOW_AIM ||
        action == SWMP_PROXY_HORSE_BOW_BACK_LOAD || action == SWMP_PROXY_HORSE_BOW_BACK_AIM;
}

static bool directed_bow_action(SwmpProxyAction action) {
    return action == SWMP_PROXY_BOW_AIM || action == SWMP_PROXY_BOW_SHOOT || action == SWMP_PROXY_BOW_WALK_AIM;
}

static bool scope_action(SwmpProxyAction action) {
    return action >= SWMP_PROXY_SCOPE_WAIT && action <= SWMP_PROXY_SCOPE_WALK_RIGHT;
}

static bool slate_action(SwmpProxyAction action) {
    return (action >= SWMP_PROXY_RUNE_READY && action <= SWMP_PROXY_MAGNESIS_HOLD) ||
        (action >= SWMP_PROXY_RUNE_WALK && action <= SWMP_PROXY_MAGNESIS_WALK) || scope_action(action) ||
        action == SWMP_PROXY_BOMB_READY ||
        (action >= SWMP_PROXY_RUNE_CAST_LEFT && action <= SWMP_PROXY_RUNE_CAST_RIGHT_HAND_BACK_RIGHT);
}

static void sample_rune(Cpu *cpu, uint64_t actor, uint64_t heap_size, const float pos[3], SwmpPlayerSnapshot *sample) {
    if (!slate_action(sample->action) || !g_site.mp_rune_manager) return;
    uint64_t manager = LD64(g_site.mp_rune_manager);
    if (!heap_object(manager, heap_size, 0x24c)) return;
    static const uint8_t runes[] = {
        [0] = SWMP_RUNE_BOMB, [1] = SWMP_RUNE_BOMB,
        [2] = SWMP_RUNE_MAGNESIS, [3] = SWMP_RUNE_STASIS, [4] = SWMP_RUNE_CRYONIS, [7] = SWMP_RUNE_AMIIBO,
    };
    unsigned selected = LD32(manager + 0x248);
    // The scope raises the Slate whichever rune is selected.
    uint8_t rune = scope_action(sample->action) ? SWMP_RUNE_SCOPE : selected < sizeof runes ? runes[selected] : 0;
    if (!rune) return;

    // The Sheikah Slate is attached through Link's extra-armor index 5.
    uint64_t index = actor + 0x2440;
    if (!heap_object(index, heap_size, 0x10)) return;
    Cpu scratch = *cpu;
    scratch.sp -= 0x40;
    uint64_t link = scratch.sp + 0x10;
    memset((void *)(uintptr_t)link, 0, 0x18);
    uint64_t slate = call(&scratch, g_site.actor_index_resolve, index, link, 0);
    if (heap_object(slate, heap_size, 0x3c8) && LD64(link + 8) == slate && LD8(slate + 0x64) == 1 &&
        !(LD32(slate + 0x78) & 1) && action_named(LD64(slate + 0x10), "Item_Conductor") &&
        sample_gear_pose(slate, pos, sample->rotation[1], &sample->rune_pose))
        sample->rune = rune;
    call(&scratch, g_site.actor_link_release, link, 0, 0);
}

static SwmpArrow sample_arrow(uint64_t bow, uint64_t heap_size, const float pos[3], SwmpPlayerSnapshot *sample) {
    // The bow's attached actor becomes a projectile on release. Sample it only while nocked.
    uint64_t arrow = LD64(bow + 0x88);
    if (!heap_object(arrow, heap_size, 0x3c8) || LD8(arrow + 0x64) != 1 || (LD32(arrow + 0x78) & 1))
        return SWMP_ARROW_NONE;
    uint64_t name = LD64(arrow + 0x10);
    for (unsigned i = SWMP_ARROW_NORMAL; i < SWMP_ARROW_COUNT; i++) {
        const SwmpGearAsset *asset = &swmp_gear_assets[SWMP_ARROW_ASSET_BASE + i];
        if (action_named(name, asset->model_user))
            return sample_gear_pose(arrow, pos, sample->rotation[1], &sample->arrow_pose) ? i : SWMP_ARROW_NONE;
    }
    return SWMP_ARROW_NONE;
}

static void sample_rider(uint64_t actor, uint64_t heap_size, uint64_t now, SwmpPlayerSnapshot *sample);
static void interpolate_rider(const SwmpRiderPose *a, const SwmpRiderPose *b, float t, SwmpRiderPose *out);
static bool update_rider(uint64_t actor, const Pose *pose, const SwmpPlayerSnapshot *sample, float (*out)[16]);

static SwmpPlayerSnapshot sample_player(Cpu *cpu, uint64_t now, uint64_t *player, SwmpGearSet *gear,
                                        ItemRef equipped[SWMP_GEAR_SLOTS]) {
    SwmpPlayerSnapshot sample = {0};
    if (!g_site.player_info || framepace_title_ui() || framepace_loading_ui()) return sample;
    uint32_t area = game_place_area_id();
    if (!area) return sample;
    uint64_t info = LD64(g_site.player_info), heap_size = kernel_heap_size();
    if (!heap_object(info, heap_size, 0x94)) return sample;
    uint64_t actor = LD64(info + 0x60);
    if (!heap_object(actor, heap_size, 0x7c) || LD8(actor + 0x64) != 1 || (LD32(actor + 0x78) & 1))
        return sample;
    // PlayerInfo publishes this copy every game update. The writable position chain can change during gameplay.
    float p[3];
    memcpy(p, (const void *)(uintptr_t)(info + 0x88), sizeof p);
    if (!valid_position(p)) return sample;
    if (local_actor != actor || local_area != area) {
        local_yaw = local_bow_pitch = 0;
        local_motion_at = 0;
        local_jumping = false;
        local_traversal.action = SWMP_PROXY_IDLE;
        local_throw = (ThrowState){0};
        local_horse_attack = SWMP_PROXY_IDLE;
        local_pouch_at = 0;
        local_armor_at = 0;
        memset(&local_armor, 0, sizeof local_armor);
        local_bomb_shape = SWMP_BOMB_NONE;
        local_detonated_at = 0;
    }
    for (unsigned i = 0; i < 3; i++) sample.position_mm[i] = (int32_t)lround((double)p[i] * 1000);
    bool has_facing = sample_facing(actor, heap_size, p);
    sample.rotation[1] = local_yaw;
    uint64_t bow = 0, shield = 0;
    bool shield_raised = false;
    *gear = sample_gear(cpu, actor, heap_size, p, &sample, &bow, &shield, &shield_raised, equipped);
    sample_armor(cpu, actor, heap_size, now, gear);
    const SwmpGearPose *weapon_pose = (sample.flags & SWMP_PLAYER_WEAPON_POSE) ?
        &sample.gear_pose[SWMP_GEAR_WEAPON] : NULL;
    const SwmpGearPose *bow_pose = (sample.flags & SWMP_PLAYER_BOW_POSE) ? &sample.gear_pose[SWMP_GEAR_BOW] : NULL;
    uint64_t container = pouch_container(actor, heap_size);
    unsigned count = container ? LD32(container + 0x6c) : 0;
    // The bow model's state also distinguishes a held bow from one on Link's back.
    if (bow) sample.bow_animation = sample_bow_animation(cpu, bow, heap_size);
    sample.action = sample_action(cpu, actor, heap_size, *gear, weapon_pose, bow_pose, shield_raised,
                                  count <= SWMP_HELD_MATERIAL_LIMIT ? count : 0, p, now, &sample);
    if (!strcmp(g_game_version, "1.9.0")) {
        const char *event = framepace_event_name();
        if (!strcmp(event, "Demo007_1") && sample.action == SWMP_PROXY_IDLE &&
            (local_traversal.action == SWMP_PROXY_CAMP_SIT || local_traversal.action == SWMP_PROXY_CAMP_WAIT)) {
            sample.action = SWMP_PROXY_CAMP_WAIT;
        } else if (!strcmp(event, "Demo008_3")) {
            uint64_t controller = animation_controller(actor, heap_size);
            float frame, duration;
            if (controller && animation_frame(controller, heap_size, &frame, &duration) &&
                duration == equipment_sync_frames(SWMP_PROXY_SHRINE_EXIT))
                sample.action = SWMP_PROXY_SHRINE_EXIT;
        } else if (!strcmp(event, "Demo008_4") && sample.action == SWMP_PROXY_IDLE) {
            // The exit event walks Link off the elevator under scripted movement.
            uint64_t controller = animation_controller(actor, heap_size);
            if (controller && g_site.mp_anim_current && !strcmp(animation_state(cpu, controller, 0, 0), "DemoMove"))
                sample.action = SWMP_PROXY_WALK;
        }
        if (g_site.mp_warp_amount) {
            bool arriving = !strcmp(event, "Demo005_1");
            if (arriving || sample.action == SWMP_PROXY_WARP_DEPART || !strcmp(event, "Demo005_0")) {
                float amount;
                memcpy(&amount, (const void *)(uintptr_t)(actor + 0x4f4), sizeof amount);
                // The native demo also explicitly hides Link at the ends of the dissolve.
                if (LD32(actor + 0x518) & 0x20) amount = 1;
                if (amount >= 0 && amount <= 1) sample.warp_amount = (uint8_t)lroundf(amount * 255);
            }
            if (arriving) {
                sample.action = SWMP_PROXY_WARP_ARRIVE;
                sample.animation_activation = sample.animation_phase = 0;
            } else if (sample.warp_amount && sample.action != SWMP_PROXY_WARP_DEPART) {
                // Airborne travel can begin the dissolve without entering the standing Warp state.
                sample.action = SWMP_PROXY_WARP_DEPART;
                sample.animation_activation = sample.animation_phase = 0;
            }
        }
    }
    if (shield) sample.shield_animation = sample_shield_animation(cpu, shield, heap_size);
    if (bow && bow_holds_arrow(sample.action) && !strcmp(g_game_version, "1.9.0"))
        sample.nocked_arrow = sample_arrow(bow, heap_size, p, &sample);
    // The arrow on the bow string. A shot releases this same actor into its flight (observe_fired_arrows).
    local_bow_arrow = bow && !strcmp(g_game_version, "1.9.0") ? item_ref(LD64(bow + 0x88), heap_size) : (ItemRef){0};
    // The aiming camera moves independently of the stored orbit camera. The arrow's
    // forward axis follows the actual aim. Carry that elevation through the release.
    if ((sample.action == SWMP_PROXY_BOW_AIM || sample.action == SWMP_PROXY_BOW_WALK_AIM) && sample.nocked_arrow)
        local_bow_pitch = -sample.arrow_pose.rotation[0];
    else if (!directed_bow_action(sample.action))
        local_bow_pitch = 0;
    if (directed_bow_action(sample.action)) sample.rotation[0] = local_bow_pitch;
    if (sample.action == SWMP_PROXY_CROUCH_IDLE || sample.action == SWMP_PROXY_CROUCH_MOVE ||
        sample.action == SWMP_PROXY_WHISTLE_CROUCH || sample.action == SWMP_PROXY_WHISTLE_CROUCH_MOVE ||
        (sample.action >= SWMP_PROXY_CAMP_SIT && sample.action <= SWMP_PROXY_CAMP_STAND))
        sample.flags |= SWMP_PLAYER_CROUCHING;
    bool shield_walk = sample.action == SWMP_PROXY_SHIELD_WALK_FORWARD || sample.action == SWMP_PROXY_SWORD_GUARD_WALK_FORWARD;
    if (shield_walk || sample.action == SWMP_PROXY_SHIELD_GUARD || sample.action == SWMP_PROXY_SWORD_GUARD)
        sample.flags |= SWMP_PLAYER_GUARDING;
    if (glide_action(sample.action)) {
        sample.flags |= SWMP_PLAYER_GLIDING;
        // The actor banks into a turn through every glide clip, so it does not snap upright when the stick held
        // through a turn moves the native blend onto the forward lean. The side leans tilt Link themselves, so
        // they take half (glide_bank).
        if (has_facing) {
            sample.rotation[2] = sample_glide_bank(p, now);
        } else {
            local_motion_at = 0;
        }
    } else if (sample.action == SWMP_PROXY_CLIMB_JUMP)
        sample.action = sample_climb_jump(p, now);
    else if (sample.action == SWMP_PROXY_STEP || sample.action == SWMP_PROXY_STEP_LAND)
        sample.action = sample_step(p, now, sample.action);
    else if (sample.action == SWMP_PROXY_BOW_WALK) {
        // The held bow follows the native walk and run blend.
        SwmpProxyAction gait = sample_motion(p, now, SWMP_PROXY_WALK);
        if (gait == SWMP_PROXY_RUN || gait == SWMP_PROXY_DASH) sample.action = SWMP_PROXY_BOW_RUN;
    }
    else if (sample.action == SWMP_PROXY_WALK || sample.action == SWMP_PROXY_CLIMB_MOVE ||
             (has_facing && (sample.action == SWMP_PROXY_SWIM_MOVE || sample.action == SWMP_PROXY_SWIM_LOCK_FORWARD ||
                             shield_walk || sample.action == SWMP_PROXY_LOCKON_WALK_FORWARD ||
                             sample.action == SWMP_PROXY_SCOPE_WALK_FORWARD)))
        sample.action = sample_motion(p, now, sample.action);
    else if (sample.action == SWMP_PROXY_RUNE_WALK) {
        // The raised Slate follows the native walk and run blend.
        SwmpProxyAction gait = sample_motion(p, now, SWMP_PROXY_WALK);
        if (gait == SWMP_PROXY_RUN || gait == SWMP_PROXY_DASH) sample.action = SWMP_PROXY_RUNE_RUN;
    } else if (sample.action == SWMP_PROXY_BOMB_WALK || sample.action == SWMP_PROXY_CUBE_WALK) {
        // A carried bomb follows the same native walk and run blend.
        SwmpProxyAction gait = sample_motion(p, now, SWMP_PROXY_WALK);
        if (gait == SWMP_PROXY_RUN || gait == SWMP_PROXY_DASH) sample.action++;
    } else {
        local_motion_at = 0;
        if (sample.action == SWMP_PROXY_SWIM_LOCK_FORWARD) sample.action = SWMP_PROXY_SWIM_WAIT;
        if (sample.action == SWMP_PROXY_SHIELD_WALK_FORWARD) sample.action = SWMP_PROXY_SHIELD_GUARD;
        if (sample.action == SWMP_PROXY_SWORD_GUARD_WALK_FORWARD) sample.action = SWMP_PROXY_SWORD_GUARD;
    }
    // A drawn one-handed weapon with a shield keeps the native guard arms through a lock-on hop.
    if (sample.weapon_in_hand && gear->id[SWMP_GEAR_SHIELD] &&
        swmp_gear_family(gear->id[SWMP_GEAR_WEAPON]) == SWMP_GEAR_FAMILY_SWORD)
        sample.action = swmp_proxy_guard_hop(sample.action);
    if (!strcmp(g_game_version, "1.9.0")) {
        sample_rune(cpu, actor, heap_size, p, &sample);
        uint64_t controller = animation_controller(actor, heap_size);
        if (controller) sample.action = sample_traversal_phase(controller, heap_size, sample.action, &sample);
        if (running_action(sample.action) && !sample.held_materials) sample_running_phase(actor, heap_size, &sample);
    }
    if (sample.torch_lit && weapon_pose && weapon_pose->offset_mm[2] >= 50) {
        if (sample.action == SWMP_PROXY_SWORD_READY || sample.action == SWMP_PROXY_IDLE)
            sample.action = SWMP_PROXY_TORCH_WAIT;
        if (sample.action == SWMP_PROXY_WALK) sample.action = SWMP_PROXY_TORCH_WALK;
        if (sample.action == SWMP_PROXY_RUN || sample.action == SWMP_PROXY_DASH) sample.action = SWMP_PROXY_TORCH_RUN;
    }
    if (sample.action == SWMP_PROXY_WALK || sample.action == SWMP_PROXY_RUN || sample.action == SWMP_PROXY_DASH)
        sample.action = sample_slope(p, now, sample.action);
    else
        local_slope_at = 0;
    if (g_site.mp_health_current) {
        uint32_t life = (uint32_t)call(cpu, g_site.mp_health_current, info, 0, 0);
        if (life <= UINT16_MAX) {
            sample.health_q4 = (uint16_t)life;
            if (!life) sample.flags |= SWMP_PLAYER_DEAD;
        }
    }
    // A RomFS worker can observe a stage change while sampling the player.
    if (game_place_area_id() != area) return (SwmpPlayerSnapshot){0};
    *player = actor;
    sample.area_id = area;
    sample_ragdoll(actor, heap_size, &sample);
    sample_rider(actor, heap_size, now, &sample);
    sample.sampled_ms = (uint32_t)(now / UINT64_C(1000000));
    return sample;
}

static Pose snapshot_pose(const SwmpPlayerSnapshot *sample) {
    Pose pose = {0};
    for (unsigned i = 0; i < 3; i++) pose.position[i] = sample->position_mm[i] / 1000.0f;
    pose.yaw = sample->rotation[1] * (pi / 32768.0f);
    pose.action = sample->action < SWMP_PROXY_ACTION_COUNT ? sample->action : SWMP_PROXY_IDLE;
    if (directed_bow_action(pose.action)) pose.pitch = sample->rotation[0] * (pi / 32768.0f);
    if (glide_action(pose.action) && (sample->flags & SWMP_PLAYER_GLIDING))
        pose.roll = glide_bank(pose.action, sample->rotation[2] * (pi / 32768.0f));
    return pose;
}

static bool equipment_contains(const ItemRef equipped[SWMP_GEAR_SLOTS], ItemRef ref) {
    if (!ref.unit) return false;
    for (unsigned i = 0; i < SWMP_GEAR_SLOTS; i++)
        if (same_item(equipped[i], ref)) return true;
    return false;
}

static LocalItem *observe_item(ItemRef ref, uint64_t now, bool held, bool discarded) {
    if (!ref.unit || ref.id == UINT32_MAX) return NULL;
    LocalItem *available = NULL, *oldest = NULL;
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        LocalItem *item = &local_items[i];
        if (same_item(ref, item->ref)) {
            item->held |= held;
            item->discarded |= discarded;
            return item;
        }
        if (!item->ref.unit && !available) available = item;
        if (!item->held && (!oldest || item->observed_at < oldest->observed_at)) oldest = item;
    }
    LocalItem *item = available ? available : oldest;
    if (!item) return NULL;
    if (!++next_item_instance) ++next_item_instance;
    *item = (LocalItem){.ref = ref, .observed_at = now, .instance = next_item_instance,
                        .held = held, .discarded = discarded};
    return item;
}

static bool equipment_pickups_available(void) {
    return g_site.mp_item_durability && g_site.mp_item_modifier && g_site.mp_pouch_full &&
        g_site.mp_pouch_string && g_site.pouch_mgr &&
        g_site.pouch_lock && g_site.pouch_unlock;
}

static bool released_item_settled(Cpu *cpu, LocalItem *item, uint64_t actor, const float pos[3], uint64_t now,
                                  bool weapon) {
    if (framepace_paused()) {
        // Released materials can land in the observer's world while the owner is paused.
        // A frozen weapon projectile must still finish its flight on the owner.
        item->resting_at = 0;
        return !weapon || item->settled;
    }
    if (weapon && (!g_site.mp_item_throw_active ||
        (call(cpu, g_site.mp_item_throw_active, actor, 0, 0) & 1))) {
        item->resting_at = 0;
        return item->settled = false;
    }
    // The projectile flag can clear on impact while the weapon is still bouncing.
    // Require a stable world position over several updates, allowing physics jitter.
    float distance_sq = 0;
    for (unsigned i = 0; i < 3; i++) {
        float delta = pos[i] - item->resting_pos[i];
        distance_sq += delta * delta;
    }
    if (!item->resting_at || distance_sq > 0.0001f) {
        item->resting_at = now;
        memcpy(item->resting_pos, pos, sizeof item->resting_pos);
        if (distance_sq > 0.0001f) item->settled = false;
    }
    return item->settled = item->settled || now - item->resting_at >= UINT64_C(150000000);
}

// ItemBombStart reaches the bomb within a few frames. Its actor is deleted about 0.7 s later.
static const uint64_t bomb_detonation_ns = UINT64_C(2000000000);
// Repeat the detonated pose so an unreliable snapshot loss cannot drop the blast.
static const uint64_t bomb_blast_ns = UINT64_C(1000000000);
// A peer's hold claim stays current between its snapshots.
static const uint64_t bomb_claim_ns = UINT64_C(250000000);
// After a throw, the owner's snapshots still show the carrier's hold for a round trip.
static const uint64_t bomb_release_ns = UINT64_C(1000000000);
// A peer's pillar follows its owner's once they are this far apart (metres). Samples differ by about 2 cm.
static const float ice_follow_m = 0.05f;

// A peer's Remote Bomb that this game spawned. Link can hold it, but its owner detonates it.
static bool remote_bomb(ItemRef ref) {
    if (!ref.unit) return false;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++)
        for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++)
            if (remote_items[peer][i].bomb && same_item(remote_items[peer][i].ref, ref)) return true;
    return false;
}

// Repeat an exploded item's last pose. Receivers play the blast or break from whichever sample arrives.
static void sample_exploded(const LocalItem *item, SwmpPlayerSnapshot *sample, unsigned i) {
    SwmpItemPose *pose = &sample->items[i];
    *pose = item->pose;
    bool valid = true;
    for (unsigned axis = 0; axis < 3; axis++) {
        float offset = item->last_pos[axis] * 100 - sample->position_mm[axis] / 10.0f;
        valid &= fabsf(offset) <= INT16_MAX;
        pose->offset_cm[axis] = (int16_t)lroundf(offset);
    }
    if (!valid) *pose = (SwmpItemPose){0};
}

// Publish the break in this sample too. An empty slot would make receivers delete their copy without it.
static void mark_exploded(LocalItem *item, uint64_t now, SwmpPlayerSnapshot *sample, unsigned i) {
    item->exploded_at = now;
    item->pose.released = item->pose.exploded = true;
    item->pose.collectible = false;
    item->pose.carried_for = 0;
    sample_exploded(item, sample, i);
    LOG("[multiplayer] local %s %u %s\n", item->ice ? "Cryonis pillar" : item->arrow ? "arrow" : "Remote Bomb",
        item->instance, item->ice ? "broke" : item->arrow ? "burst" : "detonated");
}

static bool active_actor(uint64_t actor);

// The Cryonis manager keeps Link's pillars, at most three, as actor indices. Pillars it no longer
// lists broke: Cryonis on a pillar, a fourth pillar, or an attack.
static void observe_ice_blocks(Cpu *cpu, uint64_t now) {
    if (!g_site.mp_icemaker_manager || strcmp(g_game_version, "1.9.0")) return;
    uint64_t heap_size = kernel_heap_size(), manager = LD64(g_site.mp_icemaker_manager);
    if (!heap_object(manager, heap_size, 0x90)) return;
    Cpu scratch = *cpu;
    scratch.sp -= 0x40;
    uint64_t link = scratch.sp + 0x10;
    for (unsigned i = 0; i < 3; i++) {
        memset((void *)(uintptr_t)link, 0, 0x18);
        uint64_t actor = call(&scratch, g_site.actor_index_resolve, manager + 0x60 + 0x10 * i, link, 0);
        if (heap_object(actor, heap_size, 0x3c8) && LD64(link + 8) == actor && active_actor(actor) &&
            swmp_ice_block(actor_name(actor, heap_size))) {
            LocalItem *item = observe_item(item_ref(actor, heap_size), now, false, false);
            if (item) item->ice = item->listed = true;
        }
        call(&scratch, g_site.actor_link_release, link, 0, 0);
    }
}

static uint64_t resolve_item(Cpu *scratch, uint64_t addr, ItemRef ref) {
    memset((void *)(uintptr_t)addr, 0, SLOT_SIZE);
    ST64(addr + INDEX_OFFSET, ref.unit);
    ST32(addr + INDEX_OFFSET + 8, ref.id);
    uint64_t actor = resolve(scratch, addr);
    call(scratch, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
    return actor && !(LD32(actor + 0x78) & 1) ? actor : 0;
}

// A shot leaves the arrow actor flying; a cancel or a change of arrow deletes it. An arrow that left the string
// and got 2 m from Link within a second was shot: it is published as an item, so the other peers see its flight
// and where it lands, and PvP tests what it passes through (test_arrow_hits).
static const float arrow_shot_m = 2.0f;
static const uint64_t arrow_shot_ns = UINT64_C(1000000000);

static void observe_fired_arrows(Cpu *scratch, uint64_t addr, const SwmpPlayerSnapshot *sample, uint64_t now) {
    if (last_bow_arrow.unit && !same_item(last_bow_arrow, local_bow_arrow)) {
        unsigned oldest = 0;
        for (unsigned i = 1; i < sizeof released_arrows / sizeof *released_arrows; i++)
            if (released_arrows[i].at < released_arrows[oldest].at) oldest = i;
        released_arrows[oldest].ref = last_bow_arrow;
        released_arrows[oldest].at = now;
    }
    last_bow_arrow = local_bow_arrow;
    uint64_t heap_size = kernel_heap_size();
    float link[3];
    for (unsigned axis = 0; axis < 3; axis++) link[axis] = sample->position_mm[axis] / 1000.0f;
    for (unsigned i = 0; i < sizeof released_arrows / sizeof *released_arrows; i++) {
        ItemRef ref = released_arrows[i].ref;
        if (!ref.unit) continue;
        uint64_t actor = now - released_arrows[i].at < arrow_shot_ns ? resolve_item(scratch, addr, ref) : 0;
        SwmpArrow kind = actor && LD8(actor + 0x64) == 1 ? swmp_arrow_kind(actor_name(actor, heap_size)) : SWMP_ARROW_NONE;
        if (!kind) {
            released_arrows[i].ref = (ItemRef){0};
            continue;
        }
        float pos[3], distance_sq = 0;
        for (unsigned axis = 0; axis < 3; axis++) {
            memcpy(&pos[axis], (const void *)(uintptr_t)(actor + 0x398 + 16 * axis + 12), sizeof pos[axis]);
            distance_sq += (pos[axis] - link[axis]) * (pos[axis] - link[axis]);
        }
        if (!valid_position(pos) || distance_sq < arrow_shot_m * arrow_shot_m) continue;
        released_arrows[i].ref = (ItemRef){0};
        LocalItem *item = observe_item(ref, now, false, false);
        if (!item || item->arrow) continue;
        item->arrow = kind;
        memcpy(item->hit_from, link, sizeof item->hit_from);
        item->hit_from[1] += 1.4f;  // about where the bow released it
        LOG("[multiplayer] local %s %u shot\n", actor_name(actor, heap_size), item->instance);
    }
}

// The stock world pickup of one arrow, which a peer's game shows for a landed collectible arrow. Its native Take
// adds the arrow to the pouch.
static const char *arrow_pickup_actor(SwmpArrow arrow) {
    return arrow == SWMP_ARROW_NORMAL ? "Obj_ArrowNormal_A_01" : NULL;
}

// Fire, Ice, Shock and Bomb Arrows burst where they land: the other peers play the burst once.
static bool arrow_bursts(SwmpArrow arrow) {
    return arrow == SWMP_ARROW_FIRE || arrow == SWMP_ARROW_ICE || arrow == SWMP_ARROW_SHOCK || arrow == SWMP_ARROW_BOMB;
}

static void test_arrow_hits(Cpu *cpu, LocalItem *item, const float *pos, uint64_t now);
static void splash_arrow(Cpu *cpu, const LocalItem *item, uint64_t now);

static void sample_items(Cpu *cpu, uint64_t player, const ItemRef equipped[SWMP_GEAR_SLOTS],
                         bool changed, uint64_t now, SwmpPlayerSnapshot *sample) {
    ItemRef observed[SWMP_ITEM_SLOTS];
    pthread_mutex_lock(&item_lock);
    unsigned count = changed ? 0 : pending_count;
    memcpy(observed, pending_items, count * sizeof *observed);
    ItemRef weapon = equipped_items[SWMP_GEAR_WEAPON];
    memcpy(equipped_items, equipped, sizeof equipped_items);
    pending_count = 0;
    observe_drops = player != 0;
    pthread_mutex_unlock(&item_lock);

    if (changed) {
        memset(local_items, 0, sizeof local_items);
        memset(released_arrows, 0, sizeof released_arrows);
        last_bow_arrow = (ItemRef){0};
    }
    if (!player) return;
    uint64_t heap_size = kernel_heap_size();
    uint64_t container = pouch_container(player, heap_size);
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) local_items[i].held = local_items[i].listed = false;
    if (container) {
        // These are the world items in Link's CarryBox. The pause menu's
        // duplicate actors live in the manager and use menu-space transforms.
        for (unsigned i = 0; i < SWMP_HELD_MATERIAL_LIMIT; i++) {
            uint64_t index = container + POUCH_FIRST_INDEX + i * POUCH_SLOT_SIZE;
            observe_item((ItemRef){LD64(index), LD32(index + 8)}, now, true, false);
        }
    } else if (sample->action >= SWMP_PROXY_LIFT_PROP && sample->action <= SWMP_PROXY_THROW_PROP) {
        observe_item(item_ref(LD64(player + 0x88), heap_size), now, true, false);
    }
    // Link's own Remote Bomb starts in his hands. A peer's bomb he picked up stays the owner's.
    uint64_t held = LD64(player + 0x88);
    ItemRef held_ref = item_ref(held, heap_size);
    if (swmp_bomb_shape(actor_name(held, heap_size)) && !remote_bomb(held_ref))
        observe_item(held_ref, now, true, false);
    if (!changed && local_throw.releasing && !equipment_contains(equipped, weapon))
        observe_item(weapon, now, false, false);
    for (unsigned i = 0; i < count; i++) observe_item(observed[i], now, false, true);
    observe_ice_blocks(cpu, now);

    // The native detonation hides the bomb a few frames after ItemBombStart begins and deletes it later.
    bool detonating = local_detonated_at && now - local_detonated_at < bomb_detonation_ns;
    Cpu scratch = *cpu;
    scratch.sp -= SLOT_SIZE;
    uint64_t addr = scratch.sp;
    observe_fired_arrows(&scratch, addr, sample, now);
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        LocalItem *item = &local_items[i];
        if (!item->ref.unit) continue;
        if (item->exploded_at) {
            // Receivers play the blast from these repeated samples, whichever one arrives.
            if (now - item->exploded_at >= bomb_blast_ns) *item = (LocalItem){0};
            else sample_exploded(item, sample, i);
            continue;
        }
        // Receivers break their copy of a pillar from its last pose.
        if (item->ice && !item->listed) {
            if (item->pose.model) mark_exploded(item, now, sample, i);
            else *item = (LocalItem){0};
            continue;
        }
        if (equipment_contains(equipped, item->ref)) {
            // Catching a boomerang ends this loose instance. An equipped discard may
            // still be detaching when its native hook reports the actor.
            if (!item->discarded) *item = (LocalItem){0};
            continue;
        }
        // An Elemental or Bomb Arrow's actor goes away where it burst.
        bool explode = item->pose.model && ((item->bomb && detonating) || item->ice || arrow_bursts(item->arrow));
        if (!heap_object(item->ref.unit, heap_size, 0x50)) {
            if (item->arrow) test_arrow_hits(&scratch, item, NULL, now);
            if (explode && item->arrow) splash_arrow(&scratch, item, now);
            if (explode) mark_exploded(item, now, sample, i);
            else *item = (LocalItem){0};
            continue;
        }
        memset((void *)(uintptr_t)addr, 0, SLOT_SIZE);
        ST64(addr + INDEX_OFFSET, item->ref.unit);
        ST32(addr + INDEX_OFFSET + 8, item->ref.id);
        uint64_t actor = resolve(&scratch, addr);
        if (!actor || LD32(actor + 0x78) & 1 ||
            (explode && item->bomb && heap_object(actor, heap_size, 0x51c) && (LD32(actor + 0x518) & 0x20))) {
            if (item->arrow) test_arrow_hits(&scratch, item, NULL, now);
            if (explode && item->arrow) splash_arrow(&scratch, item, now);
            if (explode) mark_exploded(item, now, sample, i);
            else *item = (LocalItem){0};
        } else if (heap_object(actor, heap_size, 0x3c8) && LD8(actor + 0x64) == 1) {
            uint64_t name = LD64(actor + 0x10);
            uint32_t id = guest_range(name, 48) && memchr((const void *)(uintptr_t)name, 0, 48) ?
                swmp_item_identity((const char *)(uintptr_t)name) : 0;
            const SwmpGearModel *model = swmp_romfs_gear_model(id);
            float matrix[12];
            memcpy(matrix, (const void *)(uintptr_t)(actor + 0x398), sizeof matrix);
            float pos[] = {matrix[3], matrix[7], matrix[11]};
            // Publish where the carrier holds a claimed bomb, not where its physics body fell.
            bool claimed = !item->held && item->claim_posed && item->claim_held_at &&
                now - item->claim_held_at < bomb_claim_ns;
            if (claimed) memcpy(pos, item->claim_pos, sizeof pos);
            float offset[3];
            bool valid = model && action_named(name, model->name) && valid_position(pos);
            for (unsigned axis = 0; axis < 3; axis++) {
                offset[axis] = pos[axis] * 100 - sample->position_mm[axis] / 10.0f;
                valid &= fabsf(offset[axis]) <= INT16_MAX;
            }
            for (unsigned n = 0; n < 12; n++) valid &= isfinite(matrix[n]);
            bool burst = false;
            if (valid) {
                SwmpItemPose *pose = &sample->items[i];
                pose->model = id;
                pose->instance = item->instance;
                bool weapon = !(id & UINT32_C(0x80000000));
                item->bomb = swmp_bomb_shape(model->name) != SWMP_BOMB_NONE;
                // A bomb in a peer's hands is held for the other peers too. Their physics
                // actors would otherwise fall between the moves that follow the carrier.
                pose->released = !item->held && !(item->claim_held_at && now - item->claim_held_at < bomb_claim_ns);
                // Peers carry a bomb through the owner instead of collecting it.
                pose->collectible = !item->bomb && !item->ice && pose->released && equipment_pickups_available() &&
                    (item->discarded || released_item_settled(&scratch, item, actor, pos, now, weapon));
                if (item->arrow) {
                    // A landed Normal Arrow is collectible like a dropped material: a peer's game shows the stock
                    // single-arrow pickup there. An elemental one bursts as it comes to rest, though its native
                    // actor may stay burning for a while.
                    burst = arrow_bursts(item->arrow) && pose->collectible;
                    pose->collectible = pose->collectible && item->arrow == SWMP_ARROW_NORMAL;
                }
                if (item->held) {
                    item->resting_at = 0;
                    item->settled = false;
                }
                for (unsigned axis = 0; axis < 3; axis++) pose->offset_cm[axis] = (int16_t)lroundf(offset[axis]);
                if (claimed) memcpy(pose->rotation, item->claim_rotation, sizeof pose->rotation);
                else matrix_turns(matrix, 0, pose->rotation);
                item->pose = *pose;
                memcpy(item->last_pos, pos, sizeof item->last_pos);
                if (item->arrow) test_arrow_hits(&scratch, item, pos, now);
            } else {
                item->resting_at = 0;
                item->settled = false;
            }
            if (burst) {
                splash_arrow(&scratch, item, now);
                mark_exploded(item, now, sample, i);
            }
        }
        call(&scratch, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
    }
}

static void queue_playback(RemotePlayback *slot, const SwmpPosition *position, uint64_t now_ms) {
    unsigned count = slot->count;
    PlaybackSample *samples = slot->samples;
    uint64_t play_at = position->received_at + playback_delay_ms;
    if (count) {
        PlaybackSample *last = &samples[count - 1];
        // A host batch can relay the same source sample several times. Keep its original time.
        uint32_t elapsed = position->snapshot.sampled_ms - last->snapshot.sampled_ms;
        if (!elapsed || elapsed > UINT32_MAX / 2) return;
        if (elapsed >= SWMP_POSITION_TIMEOUT_MS) {
            count = 0;
        } else {
            play_at = last->play_at + elapsed;
            uint64_t latest = position->received_at + playback_delay_ms + SWMP_POSITION_INTERVAL_MS;
            if (play_at > latest) play_at = latest;
            // After an underrun, resume from the position we held. Playing the late
            // sample immediately would advance by several frames in a single update.
            if (count == 1 && last->play_at < now_ms) {
                last->play_at = now_ms;
                if (play_at < now_ms + SWMP_POSITION_INTERVAL_MS)
                    play_at = now_ms + SWMP_POSITION_INTERVAL_MS;
            }
            if (play_at <= last->play_at) play_at = last->play_at + 1;
        }
    }
    if (count == PLAYBACK_SAMPLES) {
        count--;
        memmove(samples, samples + 1, count * sizeof *samples);
    }
    samples[count] = (PlaybackSample){.snapshot = position->snapshot, .play_at = play_at};
    slot->count = count + 1;
}

static SwmpGearPose interpolate_gear(const SwmpGearPose *a, const SwmpGearPose *b, float t) {
    SwmpGearPose pose;
    for (unsigned i = 0; i < 3; i++) {
        pose.offset_mm[i] = (int16_t)lroundf(a->offset_mm[i] + t * (b->offset_mm[i] - a->offset_mm[i]));
        float turn = remainderf(b->rotation[i] - a->rotation[i], 65536.0f);
        pose.rotation[i] = (int16_t)lroundf(a->rotation[i] + t * turn);
    }
    return pose;
}

static void weapon_quaternion(const int16_t angles[3], float q[4]) {
    float pitch = angles[0] * (pi / 65536.0f), yaw = angles[1] * (pi / 65536.0f);
    float roll = angles[2] * (pi / 65536.0f);
    float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw), cr = cosf(roll), sr = sinf(roll);
    q[0] = cy*sp*cr + sy*cp*sr;
    q[1] = sy*cp*cr - cy*sp*sr;
    q[2] = cy*cp*sr - sy*sp*cr;
    q[3] = cy*cp*cr + sy*sp*sr;
}

static void interpolate_weapon_rotation(const SwmpGearPose *a, const SwmpGearPose *b, float t, SwmpGearPose *pose) {
    // Near vertical, the same weapon pose can be encoded with yaw and roll
    // on opposite sides of their range. Blend the rotations as a unit.
    float from[4], to[4], q[4], dot = 0, length_sq = 0;
    weapon_quaternion(a->rotation, from);
    weapon_quaternion(b->rotation, to);
    for (unsigned i = 0; i < 4; i++) dot += from[i] * to[i];
    float sign = dot < 0 ? -1.0f : 1.0f;
    for (unsigned i = 0; i < 4; i++) {
        q[i] = (1 - t) * from[i] + t * sign * to[i];
        length_sq += q[i] * q[i];
    }
    float k = 2.0f / length_sq;
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float matrix[12] = {
        1 - k*(y*y + z*z), 0, k*(x*z + w*y), 0,
        k*(x*y + w*z), 1 - k*(x*x + z*z), k*(y*z - w*x), 0,
        k*(x*z - w*y), 0, 1 - k*(x*x + y*y), 0,
    };
    matrix_turns(matrix, 0, pose->rotation);
}

static SwmpPlayerSnapshot sample_playback(RemotePlayback *slot, uint64_t now_ms, Pose *pose,
                                          bool *interpolating, bool *phase_interpolating) {
    PlaybackSample *samples = slot->samples;
    unsigned first = 0;
    while (first + 1 < slot->count && samples[first + 1].play_at <= now_ms) first++;
    if (first) {
        slot->count -= first;
        memmove(samples, samples + first, slot->count * sizeof *samples);
    }
    const SwmpPlayerSnapshot *a = &samples[0].snapshot, *b = &samples[1].snapshot;
    SwmpPlayerSnapshot result = *a;
    *pose = snapshot_pose(a);
    if (slot->count == 1 || now_ms <= samples[0].play_at) return result;

    Pose target = snapshot_pose(b);
    float distance_sq = 0;
    for (unsigned i = 0; i < 3; i++) {
        float d = target.position[i] - pose->position[i];
        distance_sq += d * d;
    }
    // A teleport is shown at its snapshot boundary.
    if (distance_sq > 9 || a->phase_id != b->phase_id) return result;

    *interpolating = true;
    float t = (float)(now_ms - samples[0].play_at) / (float)(samples[1].play_at - samples[0].play_at);
    for (unsigned i = 0; i < 3; i++) pose->position[i] += t * (target.position[i] - pose->position[i]);
    pose->yaw = remainderf(pose->yaw + t * remainderf(target.yaw - pose->yaw, 2 * pi), 2 * pi);
    pose->pitch += t * (target.pitch - pose->pitch);
    pose->roll += t * (target.roll - pose->roll);
    // Enter a sampled one-shot and its first gear pose together at the snapshot boundary.
    bool starting_clip = b->ragdoll != SWMP_POSE_RIDER && b->animation_phase && equipment_sync_frames(b->action) &&
        (!looping_action(b->action) || grounded_melee(b->action)) &&
        (a->action != b->action || a->animation_activation != b->animation_activation);
    if (!starting_clip && a->equipment_revision == b->equipment_revision) {
        for (unsigned i = 0; i < SWMP_GEAR_SLOTS; i++) {
            if (!(a->flags & b->flags & swmp_gear_pose_flag(i))) continue;
            result.gear_pose[i] = interpolate_gear(&a->gear_pose[i], &b->gear_pose[i], t);
            if (i == SWMP_GEAR_WEAPON && grounded_melee(a->action))
                interpolate_weapon_rotation(&a->gear_pose[i], &b->gear_pose[i], t, &result.gear_pose[i]);
        }
        if (a->nocked_arrow && a->nocked_arrow == b->nocked_arrow)
            result.arrow_pose = interpolate_gear(&a->arrow_pose, &b->arrow_pose, t);
    }
    if (a->horse_gait && b->horse_gait) {
        result.horse_pose = interpolate_gear(&a->horse_pose, &b->horse_pose, t);
        if (a->horse_gait == b->horse_gait && a->horse_phase && b->horse_phase)
            result.horse_phase = interpolate_phase(a->horse_phase, b->horse_phase, t, horse_loop(a->horse_gait));
    }
    if (a->rune && a->rune == b->rune)
        result.rune_pose = interpolate_gear(&a->rune_pose, &b->rune_pose, t);
    if (a->ragdoll == SWMP_POSE_RIDER && b->ragdoll == SWMP_POSE_RIDER)
        interpolate_rider(&a->rider, &b->rider, t, &result.rider);
    if (a->ragdoll == SWMP_POSE_RAGDOLL && b->ragdoll == SWMP_POSE_RAGDOLL) {
        for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++)
            for (unsigned i = 0; i < 12; i++) {
                int16_t from = a->bones[bone].matrix[i], to = b->bones[bone].matrix[i];
                result.bones[bone].matrix[i] = (int16_t)lroundf(from + (to - from) * t);
            }
    }
    if (a->action == b->action && a->animation_activation == b->animation_activation &&
        a->animation_phase && b->animation_phase) {
        result.animation_phase = interpolate_phase(a->animation_phase, b->animation_phase, t,
            looping_action(a->action));
        *phase_interpolating = true;
    }
    if (a->action == b->action)
        result.warp_amount = (uint8_t)lroundf(a->warp_amount + t * (b->warp_amount - a->warp_amount));
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        SwmpItemPose *item = &result.items[i];
        const SwmpItemPose *next = &b->items[i];
        if (!item->model || item->model != next->model || item->instance != next->instance ||
            item->released != next->released) continue;
        for (unsigned axis = 0; axis < 3; axis++) {
            item->offset_cm[axis] = (int16_t)lroundf(item->offset_cm[axis] +
                t * (next->offset_cm[axis] - item->offset_cm[axis]));
            float turn = remainderf(next->rotation[axis] - item->rotation[axis], 65536.0f);
            item->rotation[axis] = (int16_t)lroundf(item->rotation[axis] + t * turn);
        }
    }
    return result;
}

static bool update_environment(Cpu *cpu, const SwmpM1Roster *roster, uint32_t area, uint64_t now_ms,
                               SwmpEnvironment *sample) {
    if (!area || !settings_multiplayer_sync_environment() || framepace_in_event()) return false;
    float tod;
    if (roster->host) {
        if (!world_time_read(&tod) || !(tod >= 0 && tod < 360)) return false;
        *sample = (SwmpEnvironment){.time_milli = (uint32_t)(tod * 1000.0), .weather = world_weather_read(cpu)};
        world_weather_forecast(sample->forecast);
        return true;
    }

    const SwmpHostEnvironment *host = &roster->environment;
    if (host->area_id != area || now_ms - host->received_at >= SWMP_POSITION_TIMEOUT_MS) return false;
    if (!framepace_paused())
        world_time_sync(host->state.time_milli / 1000.0f, framepace_game_step_seconds());
    return false;
}

static float distance_squared(const SwmpPlayerSnapshot *local, const Pose *pose) {
    float distance_sq = 0;
    for (unsigned i = 0; i < 3; i++) {
        float d = pose->position[i] - local->position_mm[i] / 1000.0f;
        distance_sq += d * d;
    }
    return distance_sq;
}

static int pickup_item(uint32_t model) {
    const SwmpGearModel *asset = swmp_romfs_gear_model(model);
    if (!asset) return -1;
    bool material = (model & UINT32_C(0x80000000)) != 0;
    if (!material && !equipment_pickups_available()) return -1;
    for (int i = 0, count = items_count(); i < count; i++) {
        const GameItem *item = items_at(i);
        // A landed arrow is collected like a material: the pouch counts it, with no durability.
        if ((material ? item->cat == ITEMCAT_MATERIAL || item->cat == ITEMCAT_ARROW : item->cat <= ITEMCAT_SHIELD) &&
            !strcmp(item->actor, asset->name)) return i;
    }
    return -1;
}

static bool pickup_has_room(Cpu *cpu, const GameItem *item) {
    uint64_t mgr = LD64(g_site.pouch_mgr);
    if (!guest_range(mgr, 0x4449c)) return false;
    Cpu scratch = *cpu;
    scratch.sp -= 0x50;
    uint64_t name = scratch.sp;
    ST64(name, g_site.mp_pouch_string + 0x10);
    ST64(name + 8, name + 0x10);
    memcpy((void *)(uintptr_t)(name + 0x10), item->actor, strlen(item->actor) + 1);
    call(&scratch, g_site.pouch_lock, mgr + 0x28, 0, 0);
    bool room = !(call(&scratch, g_site.mp_pouch_full, mgr, name, 1) & 1);
    call(&scratch, g_site.pouch_unlock, mgr + 0x28, 0, 0);
    return room;
}

static bool read_equipment_pickup(Cpu *cpu, uint64_t actor, SwmpPickup *pickup) {
    // The native getters take an actor reference with the actor pointer at +8.
    // resolve() holds the actual actor link during both calls.
    Cpu scratch = *cpu;
    scratch.sp -= 0x20;
    uint64_t ref = scratch.sp;
    memset((void *)(uintptr_t)ref, 0, 0x20);
    ST64(ref + 8, actor);
    uint32_t life = (uint32_t)call(&scratch, g_site.mp_item_durability, ref, 0, 0);
    uint64_t modifier = call(&scratch, g_site.mp_item_modifier, ref, 0, 0);
    if (!life || life > SWMP_PICKUP_MAX_DURABILITY || !guest_range(modifier, 8)) return false;
    pickup->durability = life;
    pickup->modifier_flags = LD32(modifier);
    pickup->modifier_value = pickup->modifier_flags ? LD32(modifier + 4) : 0;
    return true;
}

static Pose item_position(const SwmpPlayerSnapshot *owner, const SwmpItemPose *item) {
    Pose pose = {0};
    for (unsigned axis = 0; axis < 3; axis++)
        pose.position[axis] = owner->position_mm[axis] / 1000.0f + item->offset_cm[axis] / 100.0f;
    return pose;
}

static bool pickup_matches(const SwmpItemPose *item, const SwmpPickup *pickup) {
    return item->collectible && item->model == pickup->model && item->instance == pickup->instance;
}

static void handle_pickup_request(Cpu *cpu, const SwmpM1Roster *roster, SwmpPlayerSnapshot *local,
                                  SwmpPickup pickup, uint64_t now_ms, bool ready) {
    SwmpItemPose *pose = &local->items[pickup.slot];
    const SwmpPosition *collector = &roster->positions[pickup.collector];
    LocalItem *item = &local_items[pickup.slot];
    const GameItem *entry = items_at(pickup_item(pickup.model));
    pickup.result = SWMP_PICKUP_DENIED;
    Pose target = item_position(local, pose);
    if (!ready || !roster->remotes.generation[pickup.collector] ||
        !swmp_position_fresh(collector, now_ms) || collector->snapshot.area_id != local->area_id ||
        collector->snapshot.phase_id != local->phase_id || distance_squared(&collector->snapshot, &target) > 12.25f ||
        !pickup_matches(pose, &pickup) || item->held || !entry) {
        swmp_m1_send_pickup(roster->lobby_generation, &pickup);
        return;
    }

    Cpu scratch = *cpu;
    scratch.sp -= SLOT_SIZE;
    uint64_t addr = scratch.sp;
    memset((void *)(uintptr_t)addr, 0, SLOT_SIZE);
    ST64(addr + INDEX_OFFSET, item->ref.unit);
    ST32(addr + INDEX_OFFSET + 8, item->ref.id);
    uint64_t actor = resolve(&scratch, addr);
    if (actor && LD8(actor + 0x64) == 1 && !(LD32(actor + 0x78) & 1) &&
        action_named(LD64(actor + 0x10), entry->actor) &&
        (entry->cat == ITEMCAT_MATERIAL || entry->cat == ITEMCAT_ARROW || read_equipment_pickup(&scratch, actor, &pickup))) {
        pickup.result = SWMP_PICKUP_GRANTED;
        if (swmp_m1_send_pickup(roster->lobby_generation, &pickup)) {
            LOG("[multiplayer] peer %u took local item %u\n", pickup.collector, pickup.instance);
            call(&scratch, g_site.mp_presence_delete, actor, 2, 0);
            *item = (LocalItem){0};
            *pose = (SwmpItemPose){0};
        }
    } else {
        swmp_m1_send_pickup(roster->lobby_generation, &pickup);
    }
    call(&scratch, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
}

static void set_take_actor(uint8_t peer, unsigned index, TakeActor actor) {
    pthread_mutex_lock(&item_lock);
    take_actors[peer][index] = actor;
    pthread_mutex_unlock(&item_lock);
}

enum { POUCH_ITEM_COUNT = 0x78, POUCH_LAST_ADDED = 0x44488, POUCH_EQUIPPED = 0x447e0 };

static void equip_collected_item(Cpu *cpu, uint64_t player, uint64_t mgr, unsigned previous_count,
                                 const GameItem *item, const SwmpPickup *grant, bool attached) {
    bool selected = false;
    call(cpu, g_site.pouch_lock, mgr + 0x28, 0, 0);
    uint64_t entry = LD64(mgr + POUCH_LAST_ADDED);
    if (LD32(mgr + POUCH_ITEM_COUNT) == previous_count + 1 &&
        heap_object(entry, kernel_heap_size(), 0x38) && LD8(entry + 0x25) &&
        action_named(LD64(entry + 0x30), item->actor)) {
        unsigned type = LD32(entry + 0x18);
        if (type == 0 || type == 1 || type == 3) {
            uint64_t saved[4];
            memcpy(saved, (const void *)(uintptr_t)(mgr + POUCH_EQUIPPED), sizeof saved);
            call(cpu, g_site.pouch_equipped_snapshot, mgr, 0, 0);
            uint64_t equipped = LD64(mgr + POUCH_EQUIPPED + type * 8);
            memcpy((void *)(uintptr_t)(mgr + POUCH_EQUIPPED), saved, sizeof saved);
            if (!equipped) call(cpu, g_site.mp_pouch_equip_last, mgr, 0, 0);
            // Some native Takes already select the entry without attaching it.
            selected = !equipped || equipped == entry;
        }
    }
    call(cpu, g_site.pouch_unlock, mgr + 0x28, 0, 0);
    if (!selected || attached) return;

    // The ordinary equip wrapper omits the modifier. Queue both native
    // values, then signal the player update under the same lock as the wrapper.
    Cpu scratch = *cpu;
    scratch.sp -= 0x50;
    ST32(scratch.sp, grant->modifier_flags);
    ST32(scratch.sp + 4, grant->modifier_value);
    uint64_t name = scratch.sp + 0x10;
    ST64(name, g_site.mp_pouch_string + 0x10);
    ST64(name + 8, name + 0x10);
    memcpy((void *)(uintptr_t)(name + 0x10), item->actor, strlen(item->actor) + 1);
    scratch.x[0] = player;
    scratch.x[1] = name;
    scratch.x[2] = grant->durability;
    scratch.x[3] = UINT32_MAX;
    scratch.x[4] = scratch.sp;
    guest_call(&scratch, g_site.mp_player_queue_equipment);
    call(cpu, g_site.pouch_lock, player + 0xc58, 0, 0);
    ST32(player + 0xc98, LD32(player + 0xc98) | 0x20);
    call(cpu, g_site.pouch_unlock, player + 0xc58, 0, 0);
}

static bool finish_native_take(Cpu *cpu, uint64_t player, const NativeTake *take, const GameItem *item) {
    const SwmpPickup *grant = &take->pickup;
    RemoteItem *slot = &remote_items[grant->owner][grant->slot];
    if (!slot->native || !slot->retained || slot->instance != grant->instance || slot->model != grant->model)
        return false;
    uint64_t addr = item_storage[grant->slot] + grant->owner * SLOT_SIZE;
    bool discovery = take->action == TAKE_DISCOVERY;
    if (discovery && (framepace_in_event() || framepace_dialogue_ui())) return false;
    uint64_t actor = resolve(cpu, addr);
    bool ready = actor && LD8(actor + 0x64) == 1 && !(LD32(actor + 0x78) & 1);
    bool equipment = item->cat != ITEMCAT_MATERIAL && item->cat != ITEMCAT_ARROW;
    if (ready && equipment) {
        // The durability getter reads through this virtual method. The stock
        // Take action then reads both the restored life and modifier itself.
        uint64_t life = call(cpu, LD64(LD64(actor) + 0x2b8), actor, 0, 0);
        uint64_t modifier = call(cpu, g_site.mp_item_modifier, addr + LINK_OFFSET, 0, 0);
        ready = guest_range(life, 4) && guest_range(modifier, 8);
        if (ready) {
            ST32(life, grant->durability);
            ST32(modifier, grant->modifier_flags);
            ST32(modifier + 4, grant->modifier_value);
        }
    }
    bool attached = false;
    uint64_t mgr = 0, active = 0;
    unsigned previous_count = 0;
    if (ready) {
        const uint64_t methods[] = {
            g_site.mp_take_material, g_site.mp_take_weapon, g_site.mp_take_event, g_site.mp_take_discovery
        };
        // Once granted, the discovery event owns the actor. Its later pickup
        // and equipment actions must run on the original event target.
        if (discovery) set_take_actor(grant->owner, grant->slot, (TakeActor){0});
        mgr = !discovery && equipment && g_site.mp_pouch_equip_last &&
            g_site.mp_player_queue_equipment && g_site.pouch_equipped_snapshot && g_site.player_equipment ?
            LD64(g_site.pouch_mgr) : 0;
        if (!heap_object(mgr, kernel_heap_size(), POUCH_EQUIPPED + 32)) mgr = 0;
        if (mgr) previous_count = LD32(mgr + POUCH_ITEM_COUNT);
        resuming_take = actor;
        call(cpu, methods[take->action], discovery || take->action == TAKE_WEAPON ? actor : addr + LINK_OFFSET,
             take->argument, 0);
        resuming_take = 0;
        if (!discovery && equipment && g_site.player_equipment) {
            unsigned category = item->cat == ITEMCAT_BOW ? 2 : item->cat == ITEMCAT_SHIELD ? 1 : 0;
            active = call(cpu, g_site.player_equipment, player, category, 0);
            attached = active == actor && !(LD32(actor + 0x78) & 1);
        }
        LOG("[multiplayer] native %s for %s from peer %u\n",
            discovery ? "discovery started" : "Take completed", item->actor, grant->owner);
    }
    call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
    if (ready) {
        if (discovery || attached) {
            // Take can attach the world actor directly to Link. Release our
            // references without deleting the equipment Link now owns.
            call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
            call(cpu, g_site.mp_presence_release, addr, 0, 0);
        } else {
            release_actor(cpu, addr, slot->retained);
        }
        set_take_actor(grant->owner, grant->slot, (TakeActor){0});
        if (mgr && (!active || active == actor))
            equip_collected_item(cpu, player, mgr, previous_count, item, grant, attached);
        // Playback can still show pre-grant snapshots after the source retires.
        *slot = (RemoteItem){.model = grant->model, .instance = grant->instance, .taken = true};
    }
    return ready;
}

static void update_pickups(Cpu *cpu, uint64_t player, const SwmpM1Roster *roster, SwmpPlayerSnapshot *local, uint64_t now_ms,
                           bool changed) {
    uint64_t generation = roster->lobby_generation;
    NativeTake intent;
    pthread_mutex_lock(&item_lock);
    intent = take_intent;
    take_intent = (NativeTake){0};
    pthread_mutex_unlock(&item_lock);

    SwmpPickup *pending = &pending_take.pickup;
    if (changed || (pending->request && (roster->remotes.generation[pending->owner] != pending_take.owner_generation ||
        (pending->result == SWMP_PICKUP_REQUEST && now_ms - pickup_at >= 5000))))
        pending_take = (NativeTake){0};

    bool in_world = local->area_id && !(local->flags & SWMP_PLAYER_DEAD);
    bool ready = in_world && !framepace_paused();
    SwmpPickup incoming[SWMP_PICKUP_QUEUE];
    unsigned count = swmp_m1_take_pickups(generation, incoming);
    for (unsigned i = 0; i < count; i++) {
        const SwmpPickup *msg = &incoming[i];
        if (msg->result == SWMP_PICKUP_REQUEST) {
            if (msg->owner == roster->local_peer)
                handle_pickup_request(cpu, roster, local, *msg, now_ms,
                    in_world && !changed && !framepace_in_event() && !framepace_dialogue_ui());
        } else if (msg->collector == roster->local_peer && pending->result == SWMP_PICKUP_REQUEST &&
                   msg->request == pending->request && msg->owner == pending->owner &&
                   msg->slot == pending->slot && msg->instance == pending->instance &&
                   msg->model == pending->model) {
            if (msg->result == SWMP_PICKUP_GRANTED) *pending = *msg;
            else pending_take = (NativeTake){0};
        }
    }
    if (ready && pending->result == SWMP_PICKUP_GRANTED) {
        const GameItem *item = items_at(pickup_item(pending->model));
        if (item && pickup_has_room(cpu, item) && finish_native_take(cpu, player, &pending_take, item))
            pending_take = (NativeTake){0};
    }

    SwmpPickup *request = &intent.pickup;
    if (!ready || changed || pending->request || !request->model) return;
    const SwmpPosition *owner = &roster->positions[request->owner];
    intent.owner_generation = roster->remotes.generation[request->owner];
    if (!intent.owner_generation || !swmp_position_fresh(owner, now_ms) ||
        owner->snapshot.area_id != local->area_id || owner->snapshot.phase_id != local->phase_id) return;
    const GameItem *item = items_at(pickup_item(request->model));
    request->collector = roster->local_peer;
    if (item && pickup_has_room(cpu, item) &&
        swmp_random_bytes(&request->request, sizeof request->request) && request->request &&
        swmp_m1_send_pickup(generation, request)) {
        pending_take = intent;
        pickup_at = now_ms;
    }
}

static void copy_transform(uint64_t dst, const Pose *pose, float lift) {
    float s = sinf(pose->yaw), c = cosf(pose->yaw);
    float sr = sinf(pose->roll), cr = cosf(pose->roll);
    const float *pos = pose->position;
    // Bow elevation is applied in the spine track. The actor root stays upright.
    float up[3] = {-c*sr, cr, s*sr};
    float matrix[12] = {
        c*cr, up[0], s, pos[0] + lift*up[0],
        sr, up[1], 0, pos[1] + lift*up[1],
        -s*cr, up[2], c, pos[2] + lift*up[2],
    };
    memcpy((void *)(uintptr_t)dst, matrix, sizeof matrix);
}

// The placement request copies a 0xc4-byte parameter list from the argument at +0x10.
enum { SPAWN_PARAM_OFFSET = 0x10, SPAWN_PARAM_BYTES = 0xc4, SPAWN_DYE_BYTES = 13 };

static bool request_actor(Cpu *source, uint64_t addr, uint64_t context, const Pose *pose, const char *actor_name,
                          uint8_t dye) {
    Cpu cpu = *source;
    uint64_t args = 0;
    if (dye && g_site.mp_armor_dye_key) {
        cpu.sp -= 0xe0;
        args = cpu.sp;
        memset((void *)(uintptr_t)args, 0, SPAWN_PARAM_OFFSET + SPAWN_PARAM_BYTES);
        uint64_t params = args + SPAWN_PARAM_OFFSET;
        // One signed integer entry. The name points to a resident native placement key.
        ST16(params, 1);
        ST16(params + 2, SPAWN_DYE_BYTES);
        ST64(params + 4, g_site.mp_armor_dye_key);
        ST8(params + 12, 0);
        ST32(params + 13, dye);
    }
    cpu.sp -= 0x80;
    uint64_t name = cpu.sp + 0x10, transform = cpu.sp + 0x30;
    memcpy((void *)(uintptr_t)name, actor_name, strlen(actor_name) + 1);
    copy_transform(transform, pose, 0);
    cpu.x[0] = name;
    cpu.x[1] = transform;
    cpu.x[2] = context;
    cpu.x[3] = addr;
    cpu.x[4] = UINT32_MAX;  // no life override or placement ID
    cpu.x[5] = args;
    cpu.x[6] = 1;
    cpu.v[0] = UINT32_C(0x3f800000);  // unit scale in s0
    guest_call(&cpu, g_site.mp_presence_create);
    return (cpu.x[0] & 1) != 0;
}

// Horses take their mane, saddle and reins as instance parameters, like the ones the stable's horse manager makes.
// Their keys and the actor name stay in the parameter list as pointers, so they are resident.
typedef struct {
    char actor[32], mane[32], saddle[32], reins[32];
} HorseLook;

enum { HORSE_KEY_COUNT = 5, HORSE_KEY_SIZE = 0x30 };
static uint64_t horse_keys;

static bool request_horse(Cpu *source, uint64_t addr, uint64_t context, const float position[3], float yaw,
                          const HorseLook *look) {
    if (!g_site.actor_create || !g_site.actor_creator || !g_site.inst_params_vt || !g_site.inst_params_init ||
        !g_site.inst_params_add || !g_site.inst_params_add_string || !g_site.mp_anim_string) return false;
    uint64_t creator = LD64(g_site.actor_creator);
    if (!guest_range(creator, 8)) return false;
    if (!horse_keys) {
        static const char *const names[HORSE_KEY_COUNT] = {"@P", "@R", "HorseManeName", "HorseSaddleName", "HorseReinsName"};
        horse_keys = (uintptr_t)hle_alloc(HORSE_KEY_COUNT * HORSE_KEY_SIZE);
        if (!horse_keys) return false;
        for (unsigned i = 0; i < HORSE_KEY_COUNT; i++) {
            uint64_t key = horse_keys + i * HORSE_KEY_SIZE;
            ST64(key, g_site.mp_anim_string + 0x10);  // SafeString vtable address point
            ST64(key + 8, key + 16);
            strcpy((char *)(uintptr_t)(key + 16), names[i]);
        }
    }
    Cpu cpu = *source;
    cpu.sp -= 0x300;
    uint64_t pack = cpu.sp + 0x20, value = cpu.sp + 0x200, string = cpu.sp + 0x220, text = cpu.sp + 0x240;
    memset((void *)(uintptr_t)cpu.sp, 0, 0x300);
    ST64(pack, g_site.inst_params_vt + 0x10);
    call(&cpu, g_site.inst_params_init, pack + 0x10, 0, 0);
    const float placement[2][3] = {{position[0], position[1], position[2]}, {0, yaw, 0}};
    for (unsigned i = 0; i < 2; i++) {
        memcpy((void *)(uintptr_t)value, placement[i], sizeof placement[i]);
        Cpu add = cpu;
        add.x[0] = pack + 0x10;
        add.x[1] = value;
        add.x[2] = horse_keys + i * HORSE_KEY_SIZE;
        add.x[3] = sizeof placement[i];
        add.x[4] = 4;  // a vector
        guest_call(&add, g_site.inst_params_add);
    }
    const char *const parts[] = {look->mane, look->saddle, look->reins};
    ST64(string, g_site.mp_anim_string + 0x10);
    ST64(string + 8, text);
    for (unsigned i = 0; i < 3; i++) {
        if (!*parts[i]) continue;
        snprintf((char *)(uintptr_t)text, sizeof look->mane, "%s", parts[i]);
        call(&cpu, g_site.inst_params_add_string, pack + 0x10, string, horse_keys + (2 + i) * HORSE_KEY_SIZE);
    }
    snprintf((char *)(uintptr_t)text, sizeof look->actor, "%s", look->actor);
    cpu.x[0] = creator;
    cpu.x[1] = text;
    cpu.x[2] = context;
    cpu.x[3] = addr;
    cpu.x[4] = pack;
    cpu.x[5] = 0;
    cpu.x[6] = 1;
    guest_call(&cpu, g_site.actor_create);
    return (cpu.x[0] & 1) != 0;
}

static void publish_matrix(Cpu *cpu, uint64_t actor, bool reset_motion) {
    cpu->x[0] = actor;
    cpu->x[1] = cpu->sp + 0x10;
    cpu->x[2] = 1; // Publish the matrix immediately to the native model.
    // Bit 0 also resets the physics body's motion. Without it, gravity keeps
    // accelerating a carried body between the moves that hold it up.
    cpu->x[3] = reset_motion;
    guest_call(cpu, g_site.mp_presence_move);
}

static void move_actor(Cpu *source, uint64_t actor, const Pose *pose, float lift) {
    Cpu cpu = *source;
    cpu.sp -= 0x40;
    copy_transform(cpu.sp + 0x10, pose, lift);
    publish_matrix(&cpu, actor, false);
}

static void place_gear(Cpu *source, uint64_t actor, const Pose *pose, const SwmpGearPose *gear, bool reset_motion) {
    const float unit = pi / 32768.0f;
    float c = cosf(pose->yaw), s = sinf(pose->yaw);
    float x = (c * gear->offset_mm[0] + s * gear->offset_mm[2]) / 1000.0f + pose->position[0];
    float y = gear->offset_mm[1] / 1000.0f + pose->position[1];
    float z = (-s * gear->offset_mm[0] + c * gear->offset_mm[2]) / 1000.0f + pose->position[2];
    float pitch = gear->rotation[0] * unit, yaw = pose->yaw + gear->rotation[1] * unit;
    float roll = gear->rotation[2] * unit;
    float cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw), cr = cosf(roll), sr = sinf(roll);
    float matrix[12] = {
        cy*cr + sy*sp*sr, -cy*sr + sy*sp*cr, sy*cp, x,
        cp*sr, cp*cr, -sp, y,
        -sy*cr + cy*sp*sr, sy*sr + cy*sp*cr, cy*cp, z,
    };
    Cpu cpu = *source;
    cpu.sp -= 0x40;
    memcpy((void *)(uintptr_t)(cpu.sp + 0x10), matrix, sizeof matrix);
    publish_matrix(&cpu, actor, reset_motion);
}

static void move_gear(Cpu *source, uint64_t actor, const Pose *pose, const SwmpGearPose *gear) {
    place_gear(source, actor, pose, gear, false);
}

static void move_on_hand(Cpu *source, uint8_t peer, uint64_t actor, const Placeholder *link) {
    Pose root = link->applied;
    root.position[1] += link->model_lift;
    float transform[12], matrix[12];
    copy_transform((uint64_t)(uintptr_t)transform, &root, 0);
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 4; column++) {
            float value = column == 3 ? transform[row * 4 + 3] : 0;
            for (unsigned k = 0; k < 3; k++) value += transform[row * 4 + k] * link->hand[k * 4 + column];
            matrix[row * 4 + column] = value;
        }
    }
    Cpu cpu = *source;
    cpu.sp -= 0x40;
    memcpy((void *)(uintptr_t)(cpu.sp + 0x10), matrix, sizeof matrix);
    publish_matrix(&cpu, actor, false);

    RagdollRig weapon = g_site.mp_ragdoll_palette && !strcmp(g_game_version, "1.9.0") && link->body.count ?
        ragdoll_rig(actor, kernel_heap_size()) : (RagdollRig){0};
    if (!weapon.count) {
        clear_hand(peer);
        return;
    }
    pthread_mutex_lock(&ragdoll_lock);
    HandPlayback *play = &hands[peer];
    if (play->body != link->body.skeleton || play->body_resource != link->body.resource) play->hand_frame = 0;
    play->body = link->body.skeleton;
    play->body_resource = link->body.resource;
    play->weapon = weapon;
    memcpy(play->previous, play->placed, sizeof play->previous);
    for (unsigned column = 0; column < 4; column++)
        for (unsigned row = 0; row < 4; row++)
            play->placed[column * 4 + row] = row == 3 ? column == 3 : matrix[row * 4 + column];
    atomic_fetch_or(&hand_peers, 1u << peer);
    pthread_mutex_unlock(&ragdoll_lock);
}

static bool retain_actor(Cpu *cpu, uint64_t addr) {
    // Taking the completed actor clears its creation suspension.
    uint64_t actor = call(cpu, g_site.mp_presence_take, addr, 0, 0);
    if (!guest_range(actor, 0x7c)) return false;
    if (call(cpu, g_site.actor_index_assign, addr + INDEX_OFFSET, actor, 1)) return true;
    call(cpu, g_site.mp_presence_delete, actor, 2, 0);
    return false;
}

static void update_effect(Cpu *source, uint64_t actor, EffectHandle *effect, const char *key);

// The native detonation hides the bomb and deletes it about this long later, after the blast has played.
static const uint64_t bomb_effect_ns = UINT64_C(700000000);

static bool active_actor(uint64_t actor) {
    return actor && LD8(actor + 0x64) == 1 && !(LD32(actor + 0x78) & 1);
}

// The stock bomb's ELink user plays the blue blast as Chemical_Explosion. Its assets take their emitter
// matrix from the event, which the native chemical reaction places after emitting. Without that matrix
// the emitters stay at the origin with zero scale. Like BombExplode, hide the bomb's model.
static bool place_effect(Cpu *source, uint64_t actor, const char *key, const float position[3], bool hide) {
    if (!g_site.mp_effect_matrix || !heap_object(actor, kernel_heap_size(), 0x570)) return false;
    EffectHandle effect = {0};
    update_effect(source, actor, &effect, key);
    if (!effect.event) return false;
    Cpu cpu = *source;
    cpu.sp -= 0x60;
    uint64_t handle = cpu.sp, matrix = cpu.sp + 0x20;
    // ELink and SLink handles. Only the ELink event moves.
    memset((void *)(uintptr_t)handle, 0, 0x20);
    ST64(handle, effect.event);
    ST32(handle + 8, effect.id);
    const float placement[12] = {
        1, 0, 0, position[0],
        0, 1, 0, position[1],
        0, 0, 1, position[2],
    };
    memcpy((void *)(uintptr_t)matrix, placement, sizeof placement);
    call(&cpu, g_site.mp_effect_matrix, handle, matrix, 0);
    if (hide) ST32(actor + 0x518, LD32(actor + 0x518) | 0x20);
    return true;
}

static bool play_burst(Cpu *source, uint64_t actor, const char *key, const float position[3]) {
    return place_effect(source, actor, key, position, true);
}

static bool play_bomb_blast(Cpu *source, uint64_t actor, const float position[3]) {
    return play_burst(source, actor, "Chemical_Explosion", position);
}

// A peer's Elemental or Bomb Arrow burst where it landed. Its ELink user has the native chemical effects, which
// take their matrix from the event like the bomb's blast. Only the effect plays here: the arrow's owner finds the
// players it hit (PvP), so nothing here hurts Link.
static bool play_arrow_burst(Cpu *source, uint64_t actor, SwmpArrow arrow, const float position[3]) {
    const char *key = arrow == SWMP_ARROW_FIRE ? "Chemical_Fire" : arrow == SWMP_ARROW_ICE ? "Chemical_IceMagic" :
        arrow == SWMP_ARROW_SHOCK ? "Chemical_Electricity" : arrow == SWMP_ARROW_BOMB ? "Chemical_Explosion" : NULL;
    return key && play_burst(source, actor, key, position);
}

// Start a requested blast and leave it to the game, which removes the bullet after it explodes.
static void update_explosion(Cpu *cpu, uint8_t peer, unsigned i, uint64_t now) {
    Explosion *blast = &explosions[peer][i];
    if (!blast->requested) return;
    uint64_t addr = explosion_storage[i] + peer * SLOT_SIZE;
    if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
        if (retain_actor(cpu, addr)) call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
        call(cpu, g_site.mp_presence_release, addr, 0, 0);
        *blast = (Explosion){0};
    } else if (now >= blast->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
        release_actor(cpu, addr, false);
        *blast = (Explosion){0};
    }
}

// The owner's bomb detonated. With PvP, the native Explode bullet damages and knocks back the local Link
// and the local world inside its radius. The blast plays on the stock bomb. A bomb that was still
// the held alias, which has no bomb ELink user, is replaced by a stock bomb for the blast.
static void explode_remote_bomb(Cpu *cpu, uint8_t peer, unsigned i, uint64_t now, uint64_t context,
                                const Pose *target, const SwmpItemPose *pose) {
    RemoteItem *slot = &remote_items[peer][i];
    uint64_t addr = item_storage[i] + peer * SLOT_SIZE;
    bool shown = false;
    if (slot->model == pose->model && slot->instance == pose->instance && slot->retained) {
        uint64_t actor = resolve(cpu, addr);
        if (slot->native && active_actor(actor)) shown = play_bomb_blast(cpu, actor, target->position);
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
    }
    if (slot->model && !shown) release_actor(cpu, addr, slot->retained);
    const SwmpGearModel *model = swmp_romfs_gear_model(pose->model);
    Pose at = {0};
    memcpy(at.position, target->position, sizeof at.position);
    bool requested = !shown && g_site.mp_effect_matrix && model &&
        request_actor(cpu, addr, context, &at, model->name, 0);
    *slot = (RemoteItem){.model = pose->model, .instance = pose->instance, .bomb = true, .exploded = true,
                         .native = true, .retained = shown, .blast = requested,
                         .deadline = now + (shown ? bomb_effect_ns : request_ns)};
    memcpy(slot->blast_pos, target->position, sizeof slot->blast_pos);
    Explosion *blast = &explosions[peer][i];
    if (blast->requested) return;
    if (!pvp_on) {
        // Without PvP another player's blast does not hurt Link: only the sphere plays here. The owner reports
        // the damage its blast did to enemies, and the host takes all of it, since its copy took none here.
        LOG("[multiplayer] remote Remote Bomb %u from peer %u exploded at %.1f, %.1f, %.1f (no player damage)\n",
            pose->instance, peer, at.position[0], at.position[1], at.position[2]);
        return;
    }
    if (!explosion_storage[i]) explosion_storage[i] = actor_slots_alloc();
    if (!explosion_storage[i]) return;
    if (request_actor(cpu, explosion_storage[i] + peer * SLOT_SIZE, context, &at, "Explode", 0)) {
        *blast = (Explosion){.requested = true, .deadline = now + request_ns};
        RemoteBlast *record = &remote_blasts[next_remote_blast++ % (sizeof remote_blasts / sizeof *remote_blasts)];
        memcpy(record->pos, at.position, sizeof record->pos);
        record->at = now;
    }
    LOG("[multiplayer] remote Remote Bomb %u from peer %u exploded at %.1f, %.1f, %.1f\n",
        pose->instance, peer, at.position[0], at.position[1], at.position[2]);
}

// Drop this game's hold on an actor that deletes itself, such as a breaking pillar.
static void forget_actor(Cpu *cpu, uint64_t addr) {
    call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
    call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
    call(cpu, g_site.mp_presence_release, addr, 0, 0);
}

// Break the pillar at the slot's index as Cryonis does: the pillar plays its native break and deletes
// itself. The owner's manager also drops it from its list. Receivers send the message through their
// own manager, whose list does not hold peers' pillars.
static bool break_ice_block(Cpu *cpu, uint64_t addr, bool owned) {
    if (!g_site.mp_icemaker_manager || !g_site.mp_icemaker_break || !g_site.mp_link_receiver) return false;
    uint64_t manager = LD64(g_site.mp_icemaker_manager), actor = resolve(cpu, addr);
    bool broke = heap_object(manager, kernel_heap_size(), 0x190) && active_actor(actor) &&
        swmp_ice_block(actor_name(actor, kernel_heap_size()));
    if (broke) {
        uint64_t receiver = call(cpu, g_site.mp_link_receiver, addr + LINK_OFFSET, 0, 0);
        call(cpu, g_site.mp_icemaker_break, manager, receiver, owned);
    }
    call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
    return broke;
}

// For a moment after a peer's pillar breaks in this game, ask its owner to break the original.
static void sample_ice_claims(SwmpPlayerSnapshot *local, uint64_t now) {
    if (!local->area_id) return;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
            RemoteItem *slot = &remote_items[peer][i];
            if (!slot->ice || !slot->broken || now >= slot->claim_until) continue;
            unsigned free_slot = 0;
            while (free_slot < SWMP_ITEM_SLOTS && local->items[free_slot].model) free_slot++;
            if (free_slot == SWMP_ITEM_SLOTS) return;
            SwmpItemPose claim = {.model = slot->model, .instance = slot->instance, .released = true,
                                  .exploded = true, .carried_for = (uint8_t)(peer + 1)};
            bool valid = true;
            for (unsigned axis = 0; axis < 3; axis++) {
                float offset = slot->placed_pos[axis] * 100 - local->position_mm[axis] / 10.0f;
                valid &= isfinite(offset) && fabsf(offset) <= INT16_MAX;
                claim.offset_cm[axis] = valid ? (int16_t)lroundf(offset) : 0;
            }
            if (valid) local->items[free_slot] = claim;
        }
    }
}

// Break Link's own pillar where a peer broke its copy. The next sample publishes the break to everyone.
static void follow_ice_claims(Cpu *cpu, const SwmpPlayerSnapshot *sample, uint8_t local_peer, uint8_t peer) {
    uint64_t heap_size = kernel_heap_size();
    Cpu scratch = *cpu;
    scratch.sp -= SLOT_SIZE;
    uint64_t addr = scratch.sp;
    for (unsigned j = 0; j < SWMP_ITEM_SLOTS; j++) {
        const SwmpItemPose *claim = &sample->items[j];
        if (!claim->model || !claim->exploded || claim->carried_for != local_peer + 1) continue;
        for (unsigned k = 0; k < SWMP_ITEM_SLOTS; k++) {
            LocalItem *item = &local_items[k];
            if (!item->ice || !item->listed || item->exploded_at || item->instance != claim->instance ||
                item->pose.model != claim->model || !heap_object(item->ref.unit, heap_size, 0x50)) continue;
            memset((void *)(uintptr_t)addr, 0, SLOT_SIZE);
            ST64(addr + INDEX_OFFSET, item->ref.unit);
            ST32(addr + INDEX_OFFSET + 8, item->ref.id);
            if (break_ice_block(&scratch, addr, true)) {
                item->listed = false;
                LOG("[multiplayer] peer %u broke local Cryonis pillar %u\n", peer, item->instance);
            }
        }
    }
}

// Publish the pose of each peer's bomb this player carries or last threw, so its owner can follow it.
static void sample_bomb_claims(Cpu *cpu, uint64_t player, SwmpPlayerSnapshot *local) {
    if (!player || !local->area_id) return;
    uint64_t heap_size = kernel_heap_size(), held = LD64(player + 0x88);
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
            RemoteItem *slot = &remote_items[peer][i];
            if (!slot->bomb || !slot->carried || !slot->retained || slot->exploded) continue;
            unsigned free_slot = 0;
            while (free_slot < SWMP_ITEM_SLOTS && local->items[free_slot].model) free_slot++;
            if (free_slot == SWMP_ITEM_SLOTS) return;
            uint64_t addr = item_storage[i] + peer * SLOT_SIZE;
            uint64_t actor = resolve(cpu, addr);
            if (active_actor(actor) && heap_object(actor, heap_size, 0x3c8)) {
                float matrix[12];
                memcpy(matrix, (const void *)(uintptr_t)(actor + 0x398), sizeof matrix);
                SwmpItemPose claim = {.model = slot->model, .instance = slot->instance,
                                      .released = actor != held, .carried_for = (uint8_t)(peer + 1)};
                bool valid = true;
                for (unsigned axis = 0; axis < 3; axis++) {
                    float offset = matrix[axis * 4 + 3] * 100 - local->position_mm[axis] / 10.0f;
                    valid &= isfinite(offset) && fabsf(offset) <= INT16_MAX;
                    claim.offset_cm[axis] = valid ? (int16_t)lroundf(offset) : 0;
                }
                for (unsigned n = 0; n < 12; n++) valid &= isfinite(matrix[n]);
                if (valid) {
                    matrix_turns(matrix, 0, claim.rotation);
                    local->items[free_slot] = claim;
                }
            }
            call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        }
    }
}

// Place Link's own bombs where a peer carries them. Only the owner can detonate a bomb.
static void follow_bomb_claims(Cpu *cpu, const SwmpPlayerSnapshot *sample, const Pose *carrier, uint8_t local_peer,
                               uint64_t now) {
    uint64_t heap_size = kernel_heap_size();
    Cpu scratch = *cpu;
    scratch.sp -= SLOT_SIZE;
    uint64_t addr = scratch.sp;
    for (unsigned j = 0; j < SWMP_ITEM_SLOTS; j++) {
        const SwmpItemPose *claim = &sample->items[j];
        if (!claim->model || claim->carried_for != local_peer + 1) continue;
        for (unsigned k = 0; k < SWMP_ITEM_SLOTS; k++) {
            LocalItem *item = &local_items[k];
            if (!item->bomb || item->held || item->exploded_at || item->instance != claim->instance ||
                item->pose.model != claim->model || !heap_object(item->ref.unit, heap_size, 0x50)) continue;
            memset((void *)(uintptr_t)addr, 0, SLOT_SIZE);
            ST64(addr + INDEX_OFFSET, item->ref.unit);
            ST32(addr + INDEX_OFFSET + 8, item->ref.id);
            uint64_t actor = resolve(&scratch, addr);
            if (!claim->released) item->claim_held_at = now;
            if (active_actor(actor)) {
                Pose target = {0};
                for (unsigned axis = 0; axis < 3; axis++)
                    target.position[axis] = carrier->position[axis] + claim->offset_cm[axis] / 100.0f;
                SwmpGearPose orientation = {0};
                memcpy(orientation.rotation, claim->rotation, sizeof orientation.rotation);
                bool valid = valid_position(target.position);
                if (valid) place_gear(&scratch, actor, &target, &orientation, true);
                if (!claim->released) {
                    item->claim_posed = valid;
                    memcpy(item->claim_pos, target.position, sizeof item->claim_pos);
                    memcpy(item->claim_rotation, claim->rotation, sizeof item->claim_rotation);
                }
            }
            call(&scratch, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        }
    }
}

static void update_items(Cpu *cpu, uint8_t peer, uint64_t now, uint64_t context, const SwmpPlayerSnapshot *local,
                         const SwmpPlayerSnapshot *sample, const Pose *owner) {
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
        RemoteItem *slot = &remote_items[peer][i];
        const SwmpItemPose *pose = sample ? &sample->items[i] : NULL;
        update_explosion(cpu, peer, i, now);
        // A carried bomb is shown through its owner's snapshot.
        if (pose && pose->carried_for) pose = NULL;
        if (slot->taken) {
            if (pose && pose->model == slot->model && pose->instance == slot->instance) continue;
            *slot = (RemoteItem){0};
        }
        const SwmpPickup *pending = &pending_take.pickup;
        bool awaiting_take = context && pending->request && pending->owner == peer && pending->slot == i;
        bool granted = awaiting_take && pending->result == SWMP_PICKUP_GRANTED;
        SwmpItemPose granted_pose = {0};
        const SwmpGearModel *model = pose && pose->model ? swmp_romfs_gear_model(pose->model) : NULL;
        Pose target = {0};
        if (granted) {
            // Some Take states delete their actor after the deferred callback
            // returns. If needed, resume on a fresh stock actor at the Take point.
            granted_pose = (SwmpItemPose){.model = pending->model, .instance = pending->instance, .released = true};
            pose = &granted_pose;
            model = swmp_romfs_gear_model(pose->model);
            target = pending_take.target;
        } else if (model) {
            for (unsigned axis = 0; axis < 3; axis++)
                target.position[axis] = owner->position[axis] + pose->offset_cm[axis] / 100.0f;
            float radius = slot->model ? retain_radius : spawn_radius;
            if (!valid_position(target.position) || distance_squared(local, &target) > radius * radius) model = NULL;
        }
        uint64_t addr = item_storage[i] + peer * SLOT_SIZE;
        bool bomb = model && !granted && swmp_bomb_shape(model->name) != SWMP_BOMB_NONE;
        bool ice = model && !granted && swmp_ice_block(model->name);
        SwmpArrow arrow = model && !granted ? swmp_arrow_kind(model->name) : SWMP_ARROW_NONE;
        if (slot->broken) {
            // A broken pillar is not shown again while its owner still publishes it.
            if (pose && pose->model == slot->model && pose->instance == slot->instance) continue;
            *slot = (RemoteItem){.deadline = now + snapshot_ns};
        }
        if (ice && pose->exploded) {
            // The owner's pillar broke. Break this copy the same way, or remove one that never appeared.
            bool same = slot->model == pose->model && slot->instance == pose->instance;
            if (same && slot->retained && context) {
                // A copy that is already breaking here, such as from the same blast, finishes on its own.
                bool broke = break_ice_block(cpu, addr, false);
                forget_actor(cpu, addr);
                LOG("[multiplayer] remote Cryonis pillar %u from peer %u broke%s\n", pose->instance, peer,
                    broke ? "" : " (already breaking)");
                *slot = (RemoteItem){.model = pose->model, .instance = pose->instance, .ice = true, .broken = true};
            } else if (slot->model) {
                if (slot->ice) LOG("[multiplayer] remote Cryonis pillar %u from peer %u removed (broke while %s)\n",
                                   slot->instance, peer, !same ? "replaced" : !slot->retained ? "loading" : "unloaded");
                release_actor(cpu, addr, slot->retained);
                *slot = (RemoteItem){.deadline = now + snapshot_ns};
            }
            continue;
        }
        if (slot->exploded) {
            if (slot->blast && !slot->retained) {
                if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
                    slot->retained = retain_actor(cpu, addr);
                    if (!slot->retained) {
                        release_actor(cpu, addr, false);
                        slot->blast = false;
                    }
                } else if (now >= slot->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
                    release_actor(cpu, addr, false);
                    slot->blast = false;
                }
            }
            if (slot->blast && slot->retained) {
                uint64_t actor = resolve(cpu, addr);
                if (active_actor(actor)) {
                    if (slot->arrow) play_arrow_burst(cpu, actor, slot->arrow, slot->blast_pos);
                    else play_bomb_blast(cpu, actor, slot->blast_pos);
                    slot->blast = false;
                    slot->deadline = now + bomb_effect_ns;
                } else if (now >= slot->deadline) {
                    slot->blast = false;
                }
                call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            }
            if (slot->retained && !slot->blast && now >= slot->deadline) {
                release_actor(cpu, addr, true);
                slot->retained = false;
            }
            // Let a blast finish unless the local world changed.
            bool playing = context && (slot->retained || slot->blast);
            if ((pose && pose->model == slot->model && pose->instance == slot->instance) || playing) continue;
            if (slot->retained || slot->blast) release_actor(cpu, addr, slot->retained);
            *slot = (RemoteItem){.deadline = now + snapshot_ns};
        }
        if (bomb && pose->exploded) {
            if (context) explode_remote_bomb(cpu, peer, i, now, context, &target, pose);
            continue;
        }
        if (arrow && pose->exploded) {
            // The owner's arrow burst. This copy plays the burst where it is, then goes with the native effect.
            bool same = slot->model == pose->model && slot->instance == pose->instance;
            bool shown = false;
            if (same && slot->retained && context) {
                uint64_t actor = resolve(cpu, addr);
                shown = active_actor(actor) && play_arrow_burst(cpu, actor, arrow, target.position);
                call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            }
            if (slot->model && !shown) release_actor(cpu, addr, slot->retained);
            // A short flight can burst before this copy appeared: an alias plays the burst once it is ready.
            bool requested = !shown && context && g_site.mp_effect_matrix &&
                request_actor(cpu, addr, context, &target, model->actor, 0);
            LOG("[multiplayer] remote %s %u from peer %u burst at %.1f, %.1f, %.1f%s\n", model->name,
                pose->instance, peer, target.position[0], target.position[1], target.position[2],
                shown ? "" : requested ? " (on a new copy)" : " (not shown)");
            *slot = (RemoteItem){.model = pose->model, .instance = pose->instance, .arrow = arrow, .exploded = true,
                                 .retained = shown, .blast = requested,
                                 .deadline = now + (shown ? bomb_effect_ns : request_ns)};
            memcpy(slot->blast_pos, target.position, sizeof slot->blast_pos);
            continue;
        }
        // The owner's snapshot can remove the item before the reliable grant arrives.
        if (awaiting_take && !granted && (!model || slot->instance != pose->instance || slot->model != pose->model))
            continue;
        // A released bomb is the stock actor, so Link can pick it up and throw it. Its physics
        // body ignores the moves that follow the owner's hands, so a held bomb uses the alias.
        // The owner reports the bomb Link carries as held, and Link keeps his stock actor.
        // A peer's arrow in flight is its passive alias, and it hurts nothing here. Once it lies collectible, it is
        // the stock single-arrow pickup (arrow_pickup_actor), collected through its owner like a material.
        bool native = model && (!arrow || pose->collectible) && (pose->released || (bomb && slot->carried)) &&
            (bomb || ice || (g_site.mp_take_material && equipment_pickups_available() &&
            ((slot->native && slot->model == pose->model) || pickup_item(pose->model) >= 0)));
        if (slot->model && (!model || slot->model != pose->model || slot->instance != pose->instance ||
                           slot->native != native)) {
            if (slot->ice) LOG("[multiplayer] remote Cryonis pillar %u from peer %u removed (%s)\n", slot->instance,
                               peer, !pose ? "no pose" : !model ? "out of range" : "replaced");
            release_actor(cpu, addr, slot->retained);
            if (slot->native) set_take_actor(peer, i, (TakeActor){0});
            *slot = (RemoteItem){.deadline = now + snapshot_ns};
        }
        if (!model || !context) continue;
        if (!slot->model) {
            if (now < slot->deadline) continue;
            if (!item_storage[i]) {
                item_storage[i] = actor_slots_alloc();
                if (!item_storage[i]) continue;
                addr = item_storage[i] + peer * SLOT_SIZE;
            }
            if (!granted) {
                target.yaw = pose->rotation[1] * (pi / 32768.0f);
                // A pillar rises upright from the water.
                target.roll = ice ? 0 : pose->rotation[2] * (pi / 32768.0f);
            }
            const char *name = native ? (arrow ? arrow_pickup_actor(arrow) : model->name) : model->actor;
            if (name && request_actor(cpu, addr, context, &target, name, 0)) {
                *slot = (RemoteItem){.model = pose->model, .instance = pose->instance, .native = native,
                                     .bomb = bomb, .ice = ice, .arrow = arrow, .deadline = now + request_ns};
                memcpy(slot->placed_pos, target.position, sizeof slot->placed_pos);
                continue;
            }
        } else if (slot->retained) {
            uint64_t actor = resolve(cpu, addr);
            bool active = actor && LD8(actor + 0x64) == 1 && !(LD32(actor + 0x78) & 1);
            if (active) {
                if (slot->bomb) {
                    // Once Link picks the bomb up, his game moves it until its owner holds it again.
                    slot->ref = item_ref(actor, kernel_heap_size());
                    bool holding = local_actor && LD64(local_actor + 0x88) == actor;
                    if (holding && !slot->carried)
                        LOG("[multiplayer] carrying peer %u's Remote Bomb %u\n", peer, slot->instance);
                    if (holding) {
                        slot->carried = true;
                        slot->held_at = now;
                    } else if (slot->carried && !pose->released && now - slot->held_at >= bomb_release_ns) {
                        // The owner or another peer holds it now.
                        slot->carried = false;
                    }
                }
                // Follow the source through flight, then leave the native physics
                // and interaction state alone once it has reached the landing pose.
                // A pillar stays where it was created. Moving it would fight its rise.
                // A landed arrow stays where the owner's lies: the single-arrow pickup rolls away down any slope.
                if (!granted && !slot->carried && !slot->ice &&
                    (!slot->native || !slot->settled || !pose->collectible || slot->arrow)) {
                    SwmpGearPose orientation = {0};
                    memcpy(orientation.rotation, pose->rotation, sizeof orientation.rotation);
                    place_gear(cpu, actor, &target, &orientation, slot->bomb);
                    slot->settled = pose->collectible;
                }
                if (!granted && slot->ice && slot->visible && heap_object(actor, kernel_heap_size(), 0x3c8)) {
                    // A rising pillar pushes the ones it touches, in the owner's game and in this one. Keep the
                    // copy where the owner's pillar is, but not for the small differences of each sample.
                    float moved_sq = 0;
                    for (unsigned axis = 0; axis < 3; axis++) {
                        float at;
                        memcpy(&at, (const void *)(uintptr_t)(actor + 0x398 + 16 * axis + 12), sizeof at);
                        float d = target.position[axis] - at;
                        moved_sq += d * d;
                    }
                    if (moved_sq > ice_follow_m * ice_follow_m) {
                        target.yaw = pose->rotation[1] * (pi / 32768.0f);
                        place_gear(cpu, actor, &target, &(SwmpGearPose){0}, true);
                        LOG("[multiplayer] remote Cryonis pillar %u from peer %u moved %.2f m\n", slot->instance,
                            peer, sqrtf(moved_sq));
                        memcpy(slot->placed_pos, target.position, sizeof slot->placed_pos);
                    }
                }
                if (slot->native && !slot->bomb)
                    set_take_actor(peer, i, (TakeActor){.ref = item_ref(actor, kernel_heap_size()),
                        .model = slot->model, .instance = slot->instance, .collectible = pose->collectible});
                // An Elemental or Ancient Arrow flies with its native flight effect. The arrow's deletion ends it.
                if (!slot->visible && slot->arrow > SWMP_ARROW_NORMAL && slot->arrow != SWMP_ARROW_BOMB)
                    update_effect(cpu, actor, &slot->effect, "Shot");
                if (!slot->visible) LOG("[multiplayer] remote %sitem %s ready for peer %u\n",
                    slot->native ? "native " : "", model->name, peer);
                slot->visible = true;
            }
            call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            if (active || (!slot->visible && now < slot->deadline)) continue;
            if (slot->ice && slot->visible && context) {
                // The pillar broke in this game: Link's attack or his Cryonis. Its owner breaks the original.
                forget_actor(cpu, addr);
                LOG("[multiplayer] broke peer %u's Cryonis pillar %u\n", peer, slot->instance);
                slot->retained = slot->visible = false;
                slot->broken = true;
                slot->claim_until = now + bomb_blast_ns;
                continue;
            }
        } else if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
            slot->retained = retain_actor(cpu, addr);
            if (slot->retained) continue;
        } else if (now < slot->deadline && !(call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
            continue;
        }
        if (slot->ice) LOG("[multiplayer] remote Cryonis pillar %u from peer %u removed (%s)\n", slot->instance, peer,
                           slot->retained ? "never active" : "creation failed");
        release_actor(cpu, addr, slot->retained);
        if (slot->native) set_take_actor(peer, i, (TakeActor){0});
        *slot = (RemoteItem){.deadline = now + (awaiting_take ? snapshot_ns : retry_ns)};
    }
}

static bool play_animation(Cpu *source, uint64_t actor, const char *state, float blend_frames, float phase);
static void update_effect(Cpu *source, uint64_t actor, EffectHandle *effect, const char *key);

// After emitting a swing trail, the 1.9.0 player sets its length at event+0x100 and flags it in +0x180
// (0x70015202ac onward). An emit on the alias leaves the length at zero, so copy the sender's.
static void set_blur_length(const EffectHandle *effect, float length) {
    uint64_t event = effect->event;
    if (!heap_object(event, kernel_heap_size(), 0x198) || LD32(event + 0x20) != effect->id) return;
    memcpy((void *)(uintptr_t)(event + 0x100), &length, sizeof length);
    ST32(event + 0x180, LD32(event + 0x180) | 0x100);
}

static void set_warp_amount(Cpu *source, uint64_t actor, uint8_t amount) {
    if (!g_site.mp_warp_amount || !heap_object(actor, kernel_heap_size(), 0x4f8)) return;
    uint32_t bits;
    float value = amount / 255.0f;
    memcpy(&bits, &value, sizeof bits);
    if (LD32(actor + 0x4f4) == bits) return;
    Cpu cpu = *source;
    cpu.x[0] = actor;
    cpu.v[0] = bits;
    guest_call(&cpu, g_site.mp_warp_amount);
}

static uint64_t appearance_model(uint64_t actor, uint64_t heap_size) {
    if (!heap_object(actor, heap_size, 0x4e8)) return 0;
    uint64_t model = LD64(actor + 0x4e0);
    return heap_object(model, heap_size, 0xe0) ? model : 0;
}

static void update_ragdoll(uint8_t peer, uint64_t actor, const Pose *pose, const SwmpPlayerSnapshot *sample) {
    if (!sample->ragdoll || !g_site.mp_ragdoll_palette || strcmp(g_game_version, "1.9.0")) {
        clear_ragdoll(peer);
        return;
    }
    RagdollRig rig = ragdoll_rig(actor, kernel_heap_size());
    if (rig.count != SWMP_RAGDOLL_BONES) {
        clear_ragdoll(peer);
        return;
    }
    static float rider[SWMP_RAGDOLL_BONES][16];  // the menu update thread's
    bool riding = sample->ragdoll == SWMP_POSE_RIDER;
    if (riding && !update_rider(actor, pose, sample, rider)) {
        clear_ragdoll(peer);
        return;
    }
    pthread_mutex_lock(&ragdoll_lock);
    RagdollPlayback *play = &ragdolls[peer];
    if (play->body.resource != rig.resource)
        memset(play->armor, 0, sizeof play->armor);
    play->body = rig;
    if (riding) memcpy(play->bones, rider, sizeof play->bones);
    for (unsigned bone = 0; !riding && bone < rig.count; bone++) {
        const int16_t *src = sample->bones[bone].matrix;
        float *dst = play->bones[bone];
        for (unsigned column = 0; column < 3; column++)
            for (unsigned row = 0; row < 3; row++)
                dst[column * 4 + row] = src[column * 3 + row] / (float)SWMP_RAGDOLL_BASIS_SCALE;
        for (unsigned row = 0; row < 3; row++)
            dst[12 + row] = pose->position[row] + src[9 + row] / 1000.0f;
        dst[15] = 1.0f;
    }
    atomic_fetch_or(&ragdoll_peers, 1u << peer);
    pthread_mutex_unlock(&ragdoll_lock);
}

static const char *ragdoll_bone_name(uint64_t bones, unsigned i) {
    uint64_t name = LD64(bones + i * 0x50);
    if (!guest_range(name, 2)) return "";
    unsigned length = LD16(name);
    if (!length || length > 63 || !guest_range(name + 2, length + 1) || LD8(name + 2 + length)) return "";
    return (const char *)(uintptr_t)(name + 2);
}

static bool proxy_head_position(uint64_t actor, float position[3]) {
    const float *head = bone_matrix(actor, kernel_heap_size(), HEAD_BONE, "Head");
    if (!head) return false;
    memcpy(position, head + 12, 3 * sizeof(float));
    return valid_position(position);
}

// The skeleton was posed with the actor's previous transform. Keep the hand in that model space
// so the weapon follows this update's transform instead of trailing it by a frame.
static void sample_proxy_hand(uint64_t actor, Placeholder *slot) {
    const float *hand = bone_matrix(actor, kernel_heap_size(), WEAPON_R_BONE, "Weapon_R");
    const float *root = (const float *)(uintptr_t)(actor + 0x398);
    slot->has_hand = hand != NULL;
    slot->body = hand ? ragdoll_rig(actor, kernel_heap_size()) : (RagdollRig){0};
    if (!hand) return;
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 4; column++) {
            float value = 0;
            for (unsigned k = 0; k < 3; k++)
                value += root[k * 4 + row] * (hand[column * 4 + k] - (column == 3 ? root[k * 4 + 3] : 0));
            slot->hand[row * 4 + column] = value;
        }
    }
}

static void update_ragdoll_armor(uint8_t peer, unsigned part, uint64_t actor) {
    if (!(posed_peers() & (1u << peer))) return;
    RagdollRig rig = ragdoll_rig(actor, kernel_heap_size());
    pthread_mutex_lock(&ragdoll_lock);
    RagdollPlayback *play = &ragdolls[peer];
    RagdollRig *current = &play->armor[part];
    if (current->skeleton != rig.skeleton || current->resource != rig.resource) {
        *current = rig;
        uint64_t source = LD64(play->body.resource + 0x18);
        uint64_t target = rig.count ? LD64(rig.resource + 0x18) : 0;
        if (!guest_range(source, play->body.count * 0x50) || !guest_range(target, rig.count * 0x50)) {
            *current = (RagdollRig){0};
        } else {
            for (unsigned bone = 0; bone < rig.count; bone++) {
                const char *name = ragdoll_bone_name(target, bone);
                int16_t match = -1;
                for (unsigned i = 0; *name && i < play->body.count; i++) {
                    if (!strcmp(name, ragdoll_bone_name(source, i))) {
                        match = (int16_t)i;
                        break;
                    }
                }
                current->source[bone] = match;
                unsigned parent = LD16(target + bone * 0x50 + 0x1a);
                current->ancestor[bone] = match >= 0 ? bone : parent < bone ? current->ancestor[parent] : -1;
            }
        }
    }
    pthread_mutex_unlock(&ragdoll_lock);
}

static void move_ragdoll_child(float *bone, const float *old_parent, const float *new_parent) {
    // An armor-only joint keeps its animated transform relative to its closest shared ancestor.
    float local[3][4];
    for (unsigned axis = 0; axis < 3; axis++) {
        const float *basis = old_parent + axis * 4;
        float length_sq = basis[0] * basis[0] + basis[1] * basis[1] + basis[2] * basis[2];
        if (!(length_sq > 0.0001f)) return;
        for (unsigned column = 0; column < 4; column++) {
            const float *input = bone + column * 4;
            const float *origin = old_parent + 12;
            float value = 0;
            for (unsigned row = 0; row < 3; row++)
                value += basis[row] * (input[row] - (column == 3 ? origin[row] : 0));
            local[axis][column] = value / length_sq;
        }
    }
    for (unsigned column = 0; column < 4; column++)
        for (unsigned row = 0; row < 3; row++)
            bone[column * 4 + row] = new_parent[row] * local[0][column] +
                new_parent[4 + row] * local[1][column] + new_parent[8 + row] * local[2][column] +
                (column == 3 ? new_parent[12 + row] : 0);
}

static void apply_ragdoll_palette(const RagdollPlayback *play, const RagdollRig *rig) {
    uint64_t world = LD64(rig->skeleton + 0x20);
    if (!heap_object(world, kernel_heap_size(), rig->count * 64)) return;
    float (*matrix)[16] = (void *)(uintptr_t)world;
    if (rig == &play->body) {
        memcpy(matrix, play->bones, sizeof play->bones);
        return;
    }
    // Apply descendants first so each unmatched bone can still read the original ancestor.
    for (int bone = rig->count - 1; bone >= 0; bone--) {
        int source = rig->source[bone], ancestor = rig->ancestor[bone];
        if (source >= 0)
            memcpy(matrix[bone], play->bones[source], sizeof matrix[bone]);
        else if (ancestor >= 0)
            move_ragdoll_child(matrix[bone], matrix[ancestor], play->bones[rig->source[ancestor]]);
    }
}

// The proxy plays the level bow clips. Its torso takes the sender's arrow elevation here.
static bool update_aim(uint8_t peer, uint64_t actor, const Pose *pose, bool aiming) {
    RagdollRig rig = {0};
    uint64_t bones = 0;
    if (aiming && g_site.mp_ragdoll_palette && !strcmp(g_game_version, "1.9.0") &&
        !(atomic_load(&ragdoll_peers) & (1u << peer))) {
        rig = ragdoll_rig(actor, kernel_heap_size());
        if (rig.count == SWMP_RAGDOLL_BONES) bones = LD64(rig.resource + 0x18);
    }
    if (!guest_range(bones, SWMP_RAGDOLL_BONES * 0x50)) {
        clear_aim(peer);
        return false;
    }
    pthread_mutex_lock(&ragdoll_lock);
    RagdollPlayback *play = &ragdolls[peer];
    if (play->body.resource != rig.resource)
        memset(play->armor, 0, sizeof play->armor);
    play->body = rig;
    if (play->aim_resource != rig.resource) {
        play->aim_spine[0] = play->aim_spine[1] = -1;
        for (unsigned bone = 0; bone < rig.count; bone++) {
            const char *name = ragdoll_bone_name(bones, bone);
            unsigned parent = LD16(bones + bone * 0x50 + 0x1a);
            uint8_t chain = parent < bone ? play->aim_chain[parent] : 0;
            for (unsigned joint = 0; joint < 2; joint++) {
                if (strcmp(name, joint ? "Spine_2" : "Spine_1")) continue;
                play->aim_spine[joint] = (int16_t)bone;
                chain = (uint8_t)(joint + 1);
            }
            play->aim_chain[bone] = chain;
        }
        play->aim_resource = rig.resource;
    }
    play->aim_pitch = fmaxf(-1.2f, fminf(1.2f, pose->pitch));
    play->aim_yaw = pose->yaw;
    bool ready = play->aim_spine[0] >= 0 && play->aim_spine[1] >= 0;
    if (ready) atomic_fetch_or(&aim_peers, 1u << peer);
    pthread_mutex_unlock(&ragdoll_lock);
    if (!ready) clear_aim(peer);
    return ready;
}

static void turn_bone(float *bone, const float turn[3][3], const float pivot[3]) {
    float out[12];
    for (unsigned column = 0; column < 4; column++) {
        const float *input = bone + column * 4;
        for (unsigned row = 0; row < 3; row++) {
            float value = 0;
            for (unsigned k = 0; k < 3; k++)
                value += turn[row][k] * (input[k] - (column == 3 ? pivot[k] : 0));
            out[column * 3 + row] = value + (column == 3 ? pivot[row] : 0);
        }
    }
    for (unsigned column = 0; column < 4; column++)
        memcpy(bone + column * 4, out + column * 3, 3 * sizeof(float));
}

static void apply_aim_palette(RagdollPlayback *play, const RagdollRig *rig) {
    uint64_t world = LD64(rig->skeleton + 0x20);
    if (!heap_object(world, kernel_heap_size(), rig->count * 64)) return;
    float (*matrix)[16] = (void *)(uintptr_t)world;
    bool body = rig == &play->body;
    uint8_t chain[SWMP_RAGDOLL_BONES];
    int spine[2] = {-1, -1};
    for (unsigned bone = 0; bone < rig->count; bone++) {
        int source = body ? (int)bone : rig->source[bone] >= 0 ? rig->source[bone] :
            rig->ancestor[bone] >= 0 ? rig->source[rig->ancestor[bone]] : -1;
        chain[bone] = source >= 0 ? play->aim_chain[source] : 0;
        for (unsigned joint = 0; joint < 2; joint++)
            if ((body || rig->source[bone] >= 0) && source == play->aim_spine[joint]) spine[joint] = (int)bone;
    }
    // Armor without spine joints turns about the body's joints from its latest palette.
    float pivot[2][3];
    for (unsigned joint = 0; joint < 2; joint++)
        memcpy(pivot[joint], spine[joint] >= 0 ? matrix[spine[joint]] + 12 : play->aim_pivot[joint], sizeof pivot[joint]);
    if (body) memcpy(play->aim_pivot, pivot, sizeof pivot);

    // Half of the elevation turns at each spine joint, about Link's lateral axis.
    float angle = -0.5f * play->aim_pitch, c = cosf(angle), s = sinf(angle);
    float axis[3] = {cosf(play->aim_yaw), 0, -sinf(play->aim_yaw)};
    float turn[3][3];
    for (unsigned row = 0; row < 3; row++)
        for (unsigned column = 0; column < 3; column++)
            turn[row][column] = (row == column ? c : 0) + (1 - c) * axis[row] * axis[column];
    turn[0][1] -= s * axis[2]; turn[0][2] += s * axis[1];
    turn[1][0] += s * axis[2]; turn[1][2] -= s * axis[0];
    turn[2][0] -= s * axis[1]; turn[2][1] += s * axis[0];
    float upper[3];
    for (unsigned row = 0; row < 3; row++) {
        upper[row] = pivot[0][row];
        for (unsigned k = 0; k < 3; k++) upper[row] += turn[row][k] * (pivot[1][k] - pivot[0][k]);
    }
    for (unsigned bone = 0; bone < rig->count; bone++)
        if (chain[bone]) turn_bone(matrix[bone], turn, pivot[0]);
    for (unsigned bone = 0; bone < rig->count; bone++)
        if (chain[bone] == 2) turn_bone(matrix[bone], turn, upper);
}

static void set_armor_visibility(Cpu *source, uint64_t body, uint64_t cover, bool visible) {
    Cpu cpu = *source;
    cpu.x[0] = 0;
    cpu.x[1] = body;
    cpu.x[2] = cover;
    cpu.x[3] = visible;
    guest_call(&cpu, g_site.mp_armor_visibility);
}

static void update_armor_visibility(Cpu *cpu, uint8_t peer) {
    Placeholder *link = &slots[peer];
    if (!g_site.mp_armor_visibility || !link->visible || !link->proxy) return;
    uint8_t visible = 0;
    for (unsigned part = 0; part < SWMP_ARMOR_SLOTS; part++)
        if (gear_slots[SWMP_FIRST_ARMOR_SLOT + part][peer].visible) visible |= 1u << part;
    if (visible == link->armor_visible) return;

    uint64_t heap_size = kernel_heap_size();
    uint64_t addr = storage + peer * SLOT_SIZE;
    uint64_t body = appearance_model(resolve(cpu, addr), heap_size);
    if (body) {
        uint8_t applied = 0;
        set_armor_visibility(cpu, body, 0, true);
        // Native Link resets the grouped meshes, then lets each active piece hide its covered groups.
        for (unsigned part = 0; part < SWMP_ARMOR_SLOTS; part++) {
            if (!(visible & (1u << part))) continue;
            uint64_t armor_addr = gear_storage[SWMP_FIRST_ARMOR_SLOT + part] + peer * SLOT_SIZE;
            uint64_t cover = appearance_model(resolve(cpu, armor_addr), heap_size);
            if (cover) {
                set_armor_visibility(cpu, body, cover, false);
                applied |= 1u << part;
            }
            call(cpu, g_site.actor_link_release, armor_addr + LINK_OFFSET, 0, 0);
        }
        link->armor_visible = applied;
    }
    call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
}

static void update_visual(Cpu *cpu, uint8_t peer, unsigned kind, uint64_t now, uint64_t context,
                          unsigned id, const SwmpGearPose *pose, const char *animation, uint8_t dye,
                          float phase, bool interpolating, const char *effect) {
    const Placeholder *link = &slots[peer];
    GearActor *slot = &gear_slots[kind][peer];
    bool skinned = kind >= SWMP_FIRST_ARMOR_SLOT;
    if (slot->gear && (slot->gear != id || (skinned && slot->dye != dye))) {
        // Arrow release and replacement are routine. Leave a send interval for deletion
        // without imposing the one-second failure backoff on the next nock.
        retire_gear(cpu, peer, kind, now + (kind == SWMP_NOCKED_ARROW_SLOT || kind == SWMP_HORSE_SLOT ||
                    kind == SWMP_RUNE_SLOT || skinned ?
                    snapshot_ns : retry_ns));
        return;
    }
    if (!link->visible || !link->proxy || !id) return;
    const SwmpArmorAsset *armor = skinned ? find_armor(kind - SWMP_FIRST_ARMOR_SLOT, id) : NULL;
    const SwmpGearModel *equipment = kind < SWMP_GEAR_SLOTS ? swmp_romfs_gear_model(id) : NULL;
    const SwmpGearAsset *auxiliary = kind >= SWMP_GEAR_SLOTS && !skinned && swmp_romfs_gear_ready(id) ?
        &swmp_gear_assets[id] : NULL;
    const char *actor_name = armor ? armor->actor : equipment ? equipment->actor : auxiliary ? auxiliary->actor : NULL;
    if (!actor_name) return;
    if (equipment && !equipment->animated) animation = NULL;
    // A delayed equipment record or a missing native pose should leave the last
    // good relative offset attached to Link while the same item is still equipped.
    if (pose) {
        slot->pose = *pose;
        slot->has_pose = true;
    }
    if (!skinned && !(slot->gear && slot->has_pose) && !pose && id != SWMP_PARAGLIDER_ASSET) return;
    if (!gear_storage[kind]) {
        gear_storage[kind] = actor_slots_alloc();
        if (!gear_storage[kind]) return;
    }
    uint64_t addr = gear_storage[kind] + peer * SLOT_SIZE;
    if (!slot->gear) {
        if (now < slot->deadline) return;
        slot->gear = id;
        slot->dye = dye;
        slot->deadline = now + request_ns;
        if (!request_actor(cpu, addr, context, &link->applied, actor_name, dye))
            retire_gear(cpu, peer, kind, now + retry_ns);
    } else if (slot->retained) {
        uint64_t actor = resolve(cpu, addr);
        bool active = actor && LD8(actor + 0x64) == 1 && !(LD32(actor + 0x78) & 1);
        if (active) {
            set_warp_amount(cpu, actor, link->warp_amount);
            if (skinned) {
                update_ragdoll_armor(peer, kind - SWMP_FIRST_ARMOR_SLOT, actor);
                move_actor(cpu, actor, &link->applied, link->model_lift);
            } else if (id == SWMP_PARAGLIDER_ASSET)
                move_actor(cpu, actor, &link->applied, 2.0f);
            else if (kind == SWMP_GEAR_WEAPON && link->hold_weapon && link->has_hand)
                move_on_hand(cpu, peer, actor, link);
            else {
                if (kind == SWMP_GEAR_WEAPON) clear_hand(peer);
                move_gear(cpu, actor, &link->applied, &slot->pose);
            }
            if (slot->effect_key != effect) {
                update_effect(cpu, actor, &slot->effect, effect);
                slot->effect_key = effect;
                // Without a length from the sender, use a typical one-handed swing's.
                if (effect && !strcmp(effect, "Blur_Default"))
                    set_blur_length(&slot->effect, (link->blur_length ? link->blur_length : 9) * SWMP_BLUR_LENGTH_UNIT);
            }
            uint8_t activation = skinned ? link->animation_activation : 0;
            bool changed = slot->animation != animation || slot->animation_activation != activation ||
                (skinned && link->animation_started == now);
            bool seek = false;
            if (kind == SWMP_HORSE_SLOT && !changed && phase >= 0 && interpolating) {
                uint64_t heap_size = kernel_heap_size();
                uint64_t controller = animation_controller(actor, heap_size);
                float frame, duration;
                if (controller && animation_frame(controller, heap_size, &frame, &duration))
                    seek = fabsf(remainderf(frame - phase * duration, duration)) > 2.0f;
            }
            if (animation && (changed || seek)) {
                float blend = seek ? 0.0f : skinned && link->animation_started == now ?
                    link->animation_blend : -1.0f;
                if (skinned) phase = link->animation_phase;
                if (play_animation(cpu, actor, animation, blend, phase)) {
                    slot->animation = animation;
                    slot->animation_activation = activation;
                }
            }
            if (!slot->visible) {
                const char *label = armor ? armor->model : equipment ? equipment->name : auxiliary->label;
                LOG("[multiplayer] remote %s ready for peer %u\n", label, peer);
            }
            slot->visible = true;
        }
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        if (!active && (slot->visible || now >= slot->deadline)) retire_gear(cpu, peer, kind, now + retry_ns);
    } else if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
        slot->retained = retain_actor(cpu, addr);
        if (!slot->retained) retire_gear(cpu, peer, kind, now + retry_ns);
    } else if (now >= slot->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
        retire_gear(cpu, peer, kind, now + retry_ns);
    }
}

static void update_gear(Cpu *cpu, uint8_t peer, uint64_t now, uint64_t context,
                        const SwmpPlayerSnapshot *sample, const SwmpEquipment *gear, SwmpProxyAction action,
                        bool interpolating) {
    bool matching_revision = gear->revision == sample->equipment_revision;
    // A held weapon follows the remote Link's hand through every swing instead of its sampled pose.
    slots[peer].hold_weapon = matching_revision && sample->weapon_in_hand &&
        (sample->flags & SWMP_PLAYER_WEAPON_POSE);
    slots[peer].blur_length = sample->weapon_blur ? sample->blur_length : 0;
    for (unsigned kind = 0; kind < SWMP_GEAR_SLOTS; kind++) {
        // The reliable update can arrive before or after its pose reaches playback.
        unsigned id = matching_revision ? gear->gear.id[kind] : gear_slots[kind][peer].gear;
        const SwmpGearPose *pose = NULL;
        const char *animation = NULL;
        const char *effect = NULL;
        if (matching_revision && (sample->flags & swmp_gear_pose_flag(kind))) {
            pose = &sample->gear_pose[kind];
            if (kind == SWMP_GEAR_BOW) animation = bow_animation_names[sample->bow_animation];
            if (kind == SWMP_GEAR_SHIELD) animation = shield_animation_names[sample->shield_animation];
            if (kind == SWMP_GEAR_WEAPON && id == SWMP_GEAR_ID(SWORD, 43) && sample->torch_lit)
                effect = "Chemical_Fire";
            // The alias carries the weapon's own ELink user, so the native trail follows its blade.
            else if (kind == SWMP_GEAR_WEAPON && sample->weapon_blur)
                effect = "Blur_Default";
        }
        update_visual(cpu, peer, kind, now, context, id, pose, animation, 0, -1, false, effect);
    }
    bool deployed = glide_action(action) && (sample->flags & SWMP_PLAYER_GLIDING);
    update_visual(cpu, peer, SWMP_PARAGLIDER_SLOT, now, context,
                  deployed ? SWMP_PARAGLIDER_ASSET : SWMP_GEAR_NONE, NULL, "Open", 0, -1, false, NULL);
    bool nocked = sample->nocked_arrow != SWMP_ARROW_NONE && bow_holds_arrow(action) &&
        matching_revision && gear_slots[SWMP_GEAR_BOW][peer].visible;
    update_visual(cpu, peer, SWMP_NOCKED_ARROW_SLOT, now, context,
                  nocked ? SWMP_ARROW_ASSET_BASE + sample->nocked_arrow : SWMP_GEAR_NONE,
                  nocked ? &sample->arrow_pose : NULL, NULL, 0, -1, false, NULL);
    static const char *const rune_effects[SWMP_RUNE_COUNT] = {
        [SWMP_RUNE_MAGNESIS] = "Item_Magne", [SWMP_RUNE_STASIS] = "Item_BitaLock",
        [SWMP_RUNE_CRYONIS] = "Item_IceMaker", [SWMP_RUNE_AMIIBO] = "Item_Amiibo",
    };
    bool slate = sample->rune && sample->rune < SWMP_RUNE_COUNT;
    update_visual(cpu, peer, SWMP_RUNE_SLOT, now, context, slate ? SWMP_RUNE_ASSET : SWMP_GEAR_NONE,
                  &sample->rune_pose, NULL, 0, -1, false, slate ? rune_effects[sample->rune] : NULL);

    const SwmpArmorCatalog *catalog = swmp_romfs_armor_catalog();
    if (!catalog) return;
    const Placeholder *link = &slots[peer];
    const char *animation = link->animation < SWMP_PROXY_ACTION_COUNT ? swmp_proxy_action_name(link->animation) : NULL;
    for (unsigned part = 0; part < SWMP_ARMOR_SLOTS; part++) {
        unsigned kind = SWMP_FIRST_ARMOR_SLOT + part;
        const GearActor *slot = &gear_slots[kind][peer];
        uint32_t id = slot->gear;
        uint8_t dye = slot->dye;
        if (matching_revision) {
            id = gear->gear.armor[part];
            dye = gear->gear.armor_dye[part];
            // Link's base model contains bare skin. The default head supplies his hair.
            if (part == SWMP_ARMOR_HEAD && !find_armor(part, id)) {
                id = catalog->defaults[part];
                dye = 0;
            }
        }
        update_visual(cpu, peer, kind, now, context, id, NULL, animation, dye, -1, false, NULL);
    }
    update_armor_visibility(cpu, peer);
}

static bool play_animation(Cpu *source, uint64_t actor, const char *state, float blend_frames, float phase) {
    if (!g_site.mp_anim_play || !g_site.mp_anim_string) return false;
    uint64_t controller = animation_controller(actor, kernel_heap_size());
    if (!controller) return false;

    Cpu cpu = *source;
    cpu.sp -= 0x40;
    uint64_t name = cpu.sp + 0x20;
    memcpy((void *)(uintptr_t)name, state, strlen(state) + 1);
    ST64(cpu.sp, g_site.mp_anim_string + 0x10);  // SafeString vtable address point
    ST64(cpu.sp + 8, name);
    cpu.x[0] = controller;
    cpu.x[1] = cpu.sp;
    cpu.x[2] = cpu.x[3] = 0;  // layer and slot
    cpu.x[4] = 1;
    uint32_t bits[2];
    memcpy(&bits[0], &blend_frames, sizeof blend_frames);
    memcpy(&bits[1], &phase, sizeof phase);
    cpu.v[0] = bits[0];
    cpu.v[1] = bits[1];
    guest_call(&cpu, g_site.mp_anim_play);
    return true;
}

static bool same_pose(const Pose *a, const Pose *b) {
    return a->yaw == b->yaw && a->roll == b->roll &&
        !memcmp(a->position, b->position, sizeof a->position);
}

static void update_effect(Cpu *source, uint64_t actor, EffectHandle *effect, const char *key) {
    if (!g_site.mp_warp_effect_key) return;
    Cpu cpu = *source;
    cpu.sp -= 0x60;
    uint64_t handle = cpu.sp + 0x20;
    uint64_t heap_size = kernel_heap_size();
    if (heap_object(effect->event, heap_size, 0x38)) {
        ST64(handle, effect->event);
        ST32(handle + 8, effect->id);
        call(&cpu, g_site.mp_warp_effect_fade, handle, 0, 0);
    }
    *effect = (EffectHandle){0};

    if (!key || !heap_object(actor, heap_size, 0x570)) return;
    uint64_t xlink = LD64(actor + 0x568);
    if (!heap_object(xlink, heap_size, 0x50)) return;
    uint64_t elink = LD64(xlink + 0x48);
    if (!heap_object(elink, heap_size, 0xd8)) return;
    uint64_t name = cpu.sp + 0x30;
    memcpy((void *)(uintptr_t)name, key, strlen(key) + 1);
    ST64(cpu.sp, g_site.mp_warp_effect_key + 0x10);
    ST64(cpu.sp + 8, 0);
    ST64(cpu.sp + 16, 0);
    if (!(call(&cpu, g_site.mp_warp_effect_lookup, elink, cpu.sp, name) & 1)) return;
    ST64(handle, 0);
    ST32(handle + 8, 0);
    call(&cpu, g_site.mp_warp_effect_emit, elink, cpu.sp, handle);
    *effect = (EffectHandle){LD64(handle), LD32(handle + 8)};
}

static void update_warp_effect(Cpu *source, uint64_t actor, Placeholder *slot, const SwmpPlayerSnapshot *sample) {
    SwmpProxyAction action = sample->action;
    if (action != SWMP_PROXY_WARP_DEPART && action != SWMP_PROXY_WARP_ARRIVE) action = SWMP_PROXY_IDLE;
    slot->warp_amount = action == SWMP_PROXY_IDLE ? 0 : sample->warp_amount;
    set_warp_amount(source, actor, slot->warp_amount);
    if (slot->warp_action == action) return;
    slot->warp_action = action;
    const char *key = action == SWMP_PROXY_WARP_DEPART ? "Demo005_0_warp" :
        action == SWMP_PROXY_WARP_ARRIVE ? "Demo005_1_warp_appear" : NULL;
    update_effect(source, actor, &slot->warp_effect, key);
}

static void update_proxy(Cpu *cpu, uint64_t actor, Placeholder *slot, const Pose *pose) {
    // The native swimmer places its model higher than the actor root. The standalone clips
    // need that lift to reach the waterline. Keep the sampled root for gear and range.
    bool swimming = pose->action == SWMP_PROXY_SWIM_WAIT || pose->action == SWMP_PROXY_SWIM_MOVE ||
        pose->action == SWMP_PROXY_SWIM_DASH || pose->action == SWMP_PROXY_WATER_SURFACE ||
        (pose->action >= SWMP_PROXY_SWIM_FAST && pose->action <= SWMP_PROXY_SWIM_LOCK_RIGHT);
    float lift = swimming ? 1.65f : 0;
    if (!slot->visible || lift != slot->model_lift || !same_pose(&slot->applied, pose)) {
        slot->applied = *pose;
        slot->model_lift = lift;
        Pose next = *pose;
        next.position[1] += lift;
        move_actor(cpu, actor, &next, 0);
    }
}

static void poll_actor(Cpu *cpu, uint8_t peer, uint64_t now, const Pose *pose, const SwmpPlayerSnapshot *sample,
                       bool phase_interpolating, const SwmpPlayerSnapshot *local, SwmpNameAnchor *anchor) {
    Placeholder *slot = &slots[peer];
    uint64_t addr = storage + peer * SLOT_SIZE;
    if (slot->retained) {
        uint64_t actor = resolve(cpu, addr);
        bool active = actor && LD8(actor + 0x64) == 1 && !(LD32(actor + 0x78) & 1);
        if (active && slot->proxy) {
            update_ragdoll(peer, actor, pose, sample);
            sample_proxy_hand(actor, slot);
            update_proxy(cpu, actor, slot, pose);
            update_warp_effect(cpu, actor, slot, sample);
            SwmpProxyAction action = swmp_proxy_carry_action(pose->action, sample->held_materials);
            static const SwmpProxyAction pitched[] = {
                [SWMP_PROXY_BOW_AIM] = SWMP_PROXY_BOW_AIM_DOWN,
                [SWMP_PROXY_BOW_SHOOT] = SWMP_PROXY_BOW_SHOOT_DOWN,
                [SWMP_PROXY_BOW_WALK_AIM] = SWMP_PROXY_BOW_WALK_AIM_DOWN,
            };
            SwmpProxyAction to = action;
            // Without the palette hook, three pitched clips approximate the elevation.
            bool aimed = update_aim(peer, actor, pose, directed_bow_action(action));
            if (directed_bow_action(action) && !aimed && fabsf(pose->pitch) >= 0.25f)
                to = pitched[action] + (pose->pitch > 0);
            bool pitch_changed = directed_bow_action(action) && slot->animation != to &&
                (slot->animation == action || slot->animation == pitched[action] ||
                 slot->animation == pitched[action] + 1);
            uint8_t activation = sample->animation_activation;
            if (!activation && slot->animation == action && looping_action(action))
                activation = slot->animation_activation;
            slot->animation_phase = -1.0f;
            bool changed = slot->animation != to || slot->animation_activation != activation;
            float phase = activation && sample->animation_phase ? (sample->animation_phase - 1) / 254.0f :
                action == SWMP_PROXY_HOLD_PROP || swmp_bomb_hold_action(action) ? 1.0f : -1.0f;
            unsigned sync_frames = equipment_sync_frames(action);
            bool loop = looping_action(action);
            bool melee = grounded_melee(action);
            bool correct_phase = !changed && phase >= 0 && (melee || (phase_interpolating && (loop || sync_frames)));
            if (!changed && (correct_phase || swmp_romfs_armor_catalog())) {
                uint64_t heap_size = kernel_heap_size();
                uint64_t controller = animation_controller(actor, heap_size);
                float frame, duration;
                bool have_frame = controller && animation_frame(controller, heap_size, &frame, &duration);
                if (have_frame)
                    slot->animation_phase = frame / duration;
                // The stowed gear follows the sender's gait. Correct meaningful drift in the
                // body and armor together while letting the native controller play between samples.
                float expected = sync_frames ? sync_frames :
                    running_action(action) ? RUNNING_FRAMES : horse_clip_duration(sample->horse_gait);
                correct_phase = correct_phase && have_frame && duration == expected;
                if (correct_phase) {
                    float drift = frame - phase * duration;
                    correct_phase = fabsf(loop ? remainderf(drift, duration) : drift) > (melee ? 0.5f : 2.0f);
                }
            }
            if (changed || correct_phase) {
                SwmpProxyAction from = slot->animation;
                // Standing Link's shield keeps moving for several updates around the guard state edge.
                bool raise = (to == SWMP_PROXY_SHIELD_GUARD || to == SWMP_PROXY_SWORD_GUARD) &&
                    (from == SWMP_PROXY_IDLE || from == SWMP_PROXY_SWORD_READY);
                bool lower = (from == SWMP_PROXY_SHIELD_GUARD || from == SWMP_PROXY_SWORD_GUARD) &&
                    (to == SWMP_PROXY_IDLE || to == SWMP_PROXY_SWORD_READY);
                bool timed_start = sync_frames && (!loop || melee) && phase >= 0;
                float blend_frames = correct_phase || timed_start ? 0.0f : raise || lower || pitch_changed ? 4.0f : -1.0f;
                // Native ParashawlGlide morphs between its leans.
                if (blend_frames < 0 && glide_action(from) && glide_action(to)) blend_frames = 10.0f;
                if (pitch_changed && phase < 0) {
                    float frame, length;
                    uint64_t heap_size = kernel_heap_size();
                    uint64_t controller = animation_controller(actor, heap_size);
                    if (controller && animation_frame(controller, heap_size, &frame, &length))
                        phase = frame / length;
                }
                if (play_animation(cpu, actor, swmp_proxy_action_name(to), blend_frames, phase)) {
                    slot->animation = to;
                    slot->animation_activation = activation;
                    slot->animation_started = now;
                    slot->animation_phase = phase;
                    slot->animation_blend = blend_frames;
                }
            }
        }
        if (active && slot->proxy && sample->warp_amount < 240 &&
            distance_squared(local, &slot->applied) <= name_radius * name_radius) {
            float *point = anchor->above_head;
            if (!proxy_head_position(actor, point) ||
                fabsf(point[0] - slot->applied.position[0]) > 2.0f ||
                fabsf(point[1] - slot->applied.position[1] - slot->model_lift) > 2.0f ||
                fabsf(point[2] - slot->applied.position[2]) > 2.0f) {
                const float *root = slot->applied.position;
                point[0] = root[0];
                point[1] = root[1] + slot->model_lift +
                    (slot->model_lift ? 0.55f : sample->flags & SWMP_PLAYER_CROUCHING ? 0.9f : 1.55f);
                point[2] = root[2];
            }
            point[1] += SWMP_PROXY_ARROW_HEIGHT;
            anchor->generation = slot->generation;
        }
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        if (active && !slot->visible) {
            slot->visible = true;
            LOG("[multiplayer] %s ready for peer %u\n", slot->proxy ? "remote Link" : "placeholder", peer);
        } else if (!active && (slot->visible || now >= slot->deadline)) {
            retire(cpu, peer, now, "native actor inactive");
        }
    } else if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
        slot->retained = retain_actor(cpu, addr);
        if (!slot->retained) retire(cpu, peer, now, "actor index unavailable");
    } else if (now >= slot->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
        retire(cpu, peer, now, "creation failed or timed out");
    }
}

#endif

// Native inventory discard paths for spawned and already-equipped actors.
void rt_mp_item_drop_ready(uint64_t actor, int equipped_only) {
#ifdef SW_MULTIPLAYER
    pthread_mutex_lock(&item_lock);
    if (observe_drops && pending_count < SWMP_ITEM_SLOTS) {
        ItemRef ref = item_ref(actor, kernel_heap_size());
        if (ref.unit && (!equipped_only || equipment_contains(equipped_items, ref)))
            pending_items[pending_count++] = ref;
    }
    pthread_mutex_unlock(&item_lock);
#else
    (void)actor;
    (void)equipped_only;
#endif
}

int rt_mp_take(uint64_t actor, unsigned action, unsigned argument) {
#ifdef SW_MULTIPLAYER
    if (!actor || actor == resuming_take) return 0;
    if (!heap_object(actor, kernel_heap_size(), 0x3c8)) return 0;
    // A Take state may already have scheduled deletion before entering the hook.
    ItemRef ref = {LD64(actor + 0x68), LD32(actor + 0x60)};
    if (!ref.unit) return 0;
    pthread_mutex_lock(&item_lock);
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
            const TakeActor *item = &take_actors[peer][i];
            if (!same_item(item->ref, ref)) continue;
            float position[3];
            for (unsigned axis = 0; axis < 3; axis++)
                memcpy(&position[axis], (const void *)(uintptr_t)(actor + 0x3a4 + 0x10 * axis), sizeof(float));
            if (item->collectible && !take_intent.pickup.model && valid_position(position)) {
                take_intent = (NativeTake){
                    .pickup = {.owner = peer, .slot = i, .model = item->model, .instance = item->instance},
                    .action = action, .argument = argument,
                };
                memcpy(take_intent.target.position, position, sizeof position);
            }
            pthread_mutex_unlock(&item_lock);
            return 1;
        }
    }
    pthread_mutex_unlock(&item_lock);
#else
    (void)actor;
    (void)action;
    (void)argument;
#endif
    return 0;
}

// Called by the native variation loader while the placement parameters are still live.
uint32_t rt_mp_armor_spawn_dye(uint64_t actor, uint64_t args) {
#ifdef SW_MULTIPLAYER
    if (!g_site.mp_armor_dye_key || !guest_range(actor, 0x18) || !guest_range(args, 0x20)) return UINT32_MAX;
    uint64_t name = LD64(actor + 0x10);
    size_t prefix = sizeof SWMP_ARMOR_ACTOR_PREFIX - 1;
    if (!guest_range(name, prefix) ||
        memcmp((const void *)(uintptr_t)name, SWMP_ARMOR_ACTOR_PREFIX, prefix)) return UINT32_MAX;

    uint64_t ref = LD64(args + 0x18);
    uint64_t params = guest_range(ref, 8) ? LD64(ref) : 0;
    if (!guest_range(params, 4 + SPAWN_DYE_BYTES) || !LD16(params) || LD16(params + 2) < SPAWN_DYE_BYTES ||
        LD64(params + 4) != g_site.mp_armor_dye_key || LD8(params + 12) != 0) return UINT32_MAX;
    uint32_t dye = LD32(params + 13);
    if (dye <= SWMP_ARMOR_DYE_MAX) return dye;
#else
    (void)actor;
    (void)args;
#endif
    return UINT32_MAX;
}

// Column-major 4x4 product of two affine matrices.
static void affine_multiply(float *out, const float *a, const float *b) {
    float result[16];
    for (unsigned column = 0; column < 4; column++) {
        for (unsigned row = 0; row < 3; row++) {
            float value = column == 3 ? a[12 + row] : 0;
            for (unsigned k = 0; k < 3; k++) value += a[k * 4 + row] * b[column * 4 + k];
            result[column * 4 + row] = value;
        }
        result[column * 4 + 3] = column == 3;
    }
    memcpy(out, result, sizeof result);
}

static bool affine_inverse(float *out, const float *m) {
    float a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], i = m[10];
    float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!(fabsf(det) > 1e-6f)) return false;
    float inv[9] = {
        (e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det,
        (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
        (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det,
    };
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) out[column * 4 + row] = inv[row * 3 + column];
        out[12 + row] = -(inv[row * 3] * m[12] + inv[row * 3 + 1] * m[13] + inv[row * 3 + 2] * m[14]);
        out[row * 4 + 3] = 0;
    }
    out[15] = 1;
    return true;
}

static void apply_hand_palette(HandPlayback *play, uint64_t skeleton) {
    uint32_t frame = atomic_load(&palette_frame);
    uint64_t heap_size = kernel_heap_size();
    if (skeleton == play->body && LD64(skeleton) == play->body_resource) {
        uint64_t world = LD64(skeleton + 0x20);
        if (!heap_object(world, heap_size, SWMP_RAGDOLL_BONES * 64)) return;
        memcpy(play->hand, (const void *)(uintptr_t)(world + WEAPON_R_BONE * 64), sizeof play->hand);
        play->hand_frame = frame;
        return;
    }
    if (skeleton != play->weapon.skeleton || LD64(skeleton) != play->weapon.resource || play->hand_frame != frame)
        return;
    uint64_t world = LD64(skeleton + 0x20);
    float inverse[16], correction[16];
    if (!heap_object(world, heap_size, play->weapon.count * 64) || !affine_inverse(inverse, play->previous)) return;
    float (*matrix)[16] = (void *)(uintptr_t)world;
    // The weapon's root bone sits at its actor matrix. Leave a model built from any other placement alone.
    float dx = matrix[0][12] - play->previous[12], dy = matrix[0][13] - play->previous[13],
        dz = matrix[0][14] - play->previous[14];
    if (!(dx * dx + dy * dy + dz * dz < 1e-4f)) return;
    affine_multiply(correction, play->hand, inverse);
    for (unsigned bone = 0; bone < play->weapon.count; bone++) affine_multiply(matrix[bone], correction, matrix[bone]);
}

// Horses another peer's game moves, and enemy copies that show another game's pose. Their AI does not run here. Read on
// the actor update threads.
enum { HORSE_COPIES = 16, ENEMY_SHADOWS = 8, HELD_ACTORS = HORSE_COPIES + ENEMY_SHADOWS };
static _Atomic uint64_t held_actors[HELD_ACTORS];
static atomic_uint held_actor_count;

int rt_mp_actor_ai_held(uint64_t actor) {
    if (!atomic_load_explicit(&held_actor_count, memory_order_relaxed)) return 0;
    for (unsigned i = 0; i < HELD_ACTORS; i++)
        if (atomic_load_explicit(&held_actors[i], memory_order_relaxed) == actor) return 1;
    return 0;
}

static void hold_actor(unsigned slot, uint64_t actor) {
    atomic_store(&held_actors[slot], actor);
    unsigned count = 0;
    for (unsigned k = 0; k < HELD_ACTORS; k++) count += atomic_load(&held_actors[k]) != 0;
    atomic_store(&held_actor_count, count);
}

// ---- Posed bodies: a held horse or enemy copy shows the skeleton another game sent. The skinning hook writes that pose
// over the one its own clip made. The actors that hang on it (a horse's mane, saddle and reins, an enemy's weapons) are
// placed by the game from that clip, so the hook moves them along: a part with the body's bone names (the mane, skinned
// to the neck) takes the sent bones by name, and anything else moves rigidly with the body bone it sits on.
enum { POSE_BONES = 160, POSED_PARTS = 48, POSED_PART_BONES = 128 };
typedef struct {
    uint64_t skeleton, resource;
    uint16_t count;
    bool native_valid;            // native holds the pose the game made, from the last palette
    float bones[POSE_BONES][16];  // the pose written over it
    float native[POSE_BONES][16];
} PosedBody;

typedef struct {
    uint64_t skeleton, resource;
    uint8_t body;
    bool by_name;
    int16_t rigid;                // the body bone it moves with, -1 until known
    uint16_t count;
    int16_t source[POSED_PART_BONES], ancestor[POSED_PART_BONES];
} PosedPart;

static PosedBody posed_bodies[HELD_ACTORS];  // horse i, then enemy shadow k at HORSE_COPIES + k
static PosedPart posed_parts[POSED_PARTS];
static _Atomic uint32_t posed_mask;
static _Atomic uint64_t posed_part_mask;

RT_ON_RESET(multiplayer_posed_reset) {
    for (unsigned i = 0; i < HELD_ACTORS; i++) atomic_store(&held_actors[i], 0);
    atomic_store(&held_actor_count, 0);
    atomic_store(&posed_mask, 0);
    atomic_store(&posed_part_mask, 0);
}

static const char *ragdoll_bone_name(uint64_t bones, unsigned i);
static void move_ragdoll_child(float *bone, const float *old_parent, const float *new_parent);

// The pose a body shows here from now on (count zero: its own clip again).
static void set_posed_body(unsigned index, uint64_t skeleton, uint64_t resource, unsigned count, const float (*bones)[16]) {
    pthread_mutex_lock(&ragdoll_lock);
    PosedBody *b = &posed_bodies[index];
    if (!count || count > POSE_BONES) {
        atomic_fetch_and(&posed_mask, ~(UINT32_C(1) << index));
        uint64_t parts = atomic_load(&posed_part_mask);
        for (unsigned k = 0; k < POSED_PARTS; k++)
            if ((parts & (UINT64_C(1) << k)) && posed_parts[k].body == index) parts &= ~(UINT64_C(1) << k);
        atomic_store(&posed_part_mask, parts);
        b->skeleton = 0;
    } else {
        if (b->skeleton != skeleton || b->resource != resource) b->native_valid = false;
        b->skeleton = skeleton;
        b->resource = resource;
        b->count = (uint16_t)count;
        memcpy(b->bones, bones, count * sizeof *bones);
        atomic_fetch_or(&posed_mask, UINT32_C(1) << index);
    }
    pthread_mutex_unlock(&ragdoll_lock);
}

// The actors that hang on a body this update. A part keeps its matching while it stays; others are dropped.
static void set_posed_parts(unsigned index, const uint64_t *actors, unsigned count, uint64_t heap_size) {
    const PosedBody *b = &posed_bodies[index];
    pthread_mutex_lock(&ragdoll_lock);
    uint64_t parts = atomic_load(&posed_part_mask), keep = 0;
    uint64_t body_bones = (atomic_load(&posed_mask) & (UINT32_C(1) << index)) ? LD64(b->resource + 0x18) : 0;
    for (unsigned n = 0; n < count && body_bones; n++) {
        RagdollRig rig = model_rig(actors[n], heap_size, POSED_PART_BONES);
        if (!rig.count) continue;
        int slot = -1, free_slot = -1;
        for (unsigned k = 0; k < POSED_PARTS; k++) {
            bool used = parts & (UINT64_C(1) << k);
            if (used && posed_parts[k].skeleton == rig.skeleton && posed_parts[k].resource == rig.resource) slot = (int)k;
            else if (!used && free_slot < 0) free_slot = (int)k;
        }
        // A new part waits for the body's first palette, which keeps the pose the game made.
        if (slot < 0 && free_slot >= 0 && b->native_valid) {
            // A part with the body's bone names is skinned to it (the mane on the neck) and takes the sent bones by name.
            // A weapon shares only Root.
            PosedPart *part = &posed_parts[free_slot];
            uint64_t target = LD64(rig.resource + 0x18), world = LD64(rig.skeleton + 0x20);
            if (!guest_range(target, rig.count * 0x50) || !heap_object(world, heap_size, rig.count * 64) ||
                !guest_range(body_bones, b->count * 0x50)) continue;
            *part = (PosedPart){.skeleton = rig.skeleton, .resource = rig.resource, .body = (uint8_t)index,
                                .rigid = -1, .count = rig.count, .by_name = true};
            unsigned matched = 0;
            for (unsigned bone = 0; bone < rig.count; bone++) {
                int16_t match = -1;
                const char *name = ragdoll_bone_name(target, bone);
                for (unsigned i = 0; *name && i < b->count; i++) {
                    if (!strcmp(name, ragdoll_bone_name(body_bones, i))) {
                        match = (int16_t)i;
                        break;
                    }
                }
                matched += match >= 0;
                part->source[bone] = match;
                unsigned parent = LD16(target + bone * 0x50 + 0x1a);
                part->ancestor[bone] = match >= 0 ? (int16_t)bone : parent < bone ? part->ancestor[parent] : -1;
            }
            if (matched < 3) part->by_name = false;
            if (!part->by_name)
                for (unsigned bone = 0; bone < rig.count; bone++) part->source[bone] = part->ancestor[bone] = -1;
            const char *label = actor_name(actors[n], heap_size);
            if (part->by_name)
                LOG("[multiplayer] %s moves with posed body %u (%u of its %u bones by name)\n", label ? label : "part",
                    index, matched, rig.count);
            else
                LOG("[multiplayer] %s moves rigidly with posed body %u\n", label ? label : "part", index);
            slot = free_slot;
        }
        if (slot >= 0) keep |= UINT64_C(1) << slot;
    }
    for (unsigned k = 0; k < POSED_PARTS; k++)
        if ((parts & (UINT64_C(1) << k)) && posed_parts[k].body == index && !(keep & (UINT64_C(1) << k)))
            parts &= ~(UINT64_C(1) << k);
    atomic_store(&posed_part_mask, parts | keep);
    pthread_mutex_unlock(&ragdoll_lock);
}

static void apply_posed_part(PosedPart *part, float (*matrix)[16]) {
    const PosedBody *b = &posed_bodies[part->body];
    for (int bone = part->count - 1; bone >= 0; bone--) {
        int source = part->source[bone], ancestor = part->ancestor[bone];
        if (source >= 0 && source < b->count) {
            memcpy(matrix[bone], b->bones[source], sizeof matrix[bone]);
            continue;
        }
        if (ancestor >= 0 && part->source[ancestor] >= 0) {
            move_ragdoll_child(matrix[bone], matrix[ancestor], b->bones[part->source[ancestor]]);
            continue;
        }
        if (!b->native_valid) continue;
        if (part->rigid < 0) {
            // The body bone nearest to the part's root, in the pose the game made.
            float best = INFINITY;
            for (unsigned i = 0; i < b->count; i++) {
                float dx = b->native[i][12] - matrix[0][12], dy = b->native[i][13] - matrix[0][13],
                    dz = b->native[i][14] - matrix[0][14], d = dx * dx + dy * dy + dz * dz;
                if (d < best) best = d, part->rigid = (int16_t)i;
            }
            if (!(best < 1.0f)) part->rigid = -1;
            if (part->rigid < 0) return;
        }
        float inverse[16], correction[16];
        if (!affine_inverse(inverse, b->native[part->rigid])) return;
        affine_multiply(correction, b->bones[part->rigid], inverse);
        affine_multiply(matrix[bone], correction, matrix[bone]);
    }
}

// Called by the skinning hook with ragdoll_lock held. True when the skeleton was a posed body or part.
static bool apply_posed_palette(uint64_t skeleton) {
    uint32_t posed = atomic_load(&posed_mask);
    if (!posed) return false;
    uint64_t heap_size = kernel_heap_size(), world = LD64(skeleton + 0x20);
    for (unsigned i = 0; i < HELD_ACTORS; i++) {
        PosedBody *b = &posed_bodies[i];
        if (!(posed & (UINT32_C(1) << i)) || b->skeleton != skeleton || LD64(skeleton) != b->resource) continue;
        if (!heap_object(world, heap_size, b->count * 64)) return true;
        memcpy(b->native, (const void *)(uintptr_t)world, b->count * sizeof *b->native);
        b->native_valid = true;
        memcpy((void *)(uintptr_t)world, b->bones, b->count * sizeof *b->bones);
        return true;
    }
    uint64_t parts = atomic_load(&posed_part_mask);
    for (unsigned k = 0; parts && k < POSED_PARTS; k++) {
        PosedPart *part = &posed_parts[k];
        if (!(parts & (UINT64_C(1) << k)) || part->skeleton != skeleton || LD64(skeleton) != part->resource) continue;
        if (!(posed & (UINT32_C(1) << part->body)) || !heap_object(world, heap_size, part->count * 64)) return true;
        apply_posed_part(part, (void *)(uintptr_t)world);
        return true;
    }
    return false;
}

void rt_mp_ragdoll_palette(uint64_t skeleton) {
#ifdef SW_MULTIPLAYER
    if (!posed_peers() && !atomic_load(&hand_peers) && !atomic_load(&posed_mask)) return;
    pthread_mutex_lock(&ragdoll_lock);
    if (apply_posed_palette(skeleton)) {
        pthread_mutex_unlock(&ragdoll_lock);
        return;
    }
    unsigned ragdoll = atomic_load(&ragdoll_peers), aim = atomic_load(&aim_peers);
    for (unsigned peer = 0; (ragdoll | aim) && peer < SWMP_MAX_PEERS; peer++) {
        if (!((ragdoll | aim) & (1u << peer))) continue;
        RagdollPlayback *play = &ragdolls[peer];
        const RagdollRig *rig = NULL;
        if (play->body.skeleton == skeleton && LD64(skeleton) == play->body.resource) rig = &play->body;
        for (unsigned part = 0; !rig && part < SWMP_ARMOR_SLOTS; part++)
            if (play->armor[part].skeleton == skeleton && LD64(skeleton) == play->armor[part].resource)
                rig = &play->armor[part];
        if (!rig) continue;
        if (ragdoll & (1u << peer)) apply_ragdoll_palette(play, rig);
        else apply_aim_palette(play, rig);
        break;
    }
    unsigned held = atomic_load(&hand_peers);
    for (unsigned peer = 0; held && peer < SWMP_MAX_PEERS; peer++)
        if (held & (1u << peer)) apply_hand_palette(&hands[peer], skeleton);
    pthread_mutex_unlock(&ragdoll_lock);
#else
    (void)skeleton;
#endif
}


// ---- Enemies (1.9.0, "Sync enemies"). Every peer keeps its own native enemies, so each one fights the player
// in front of it. The host numbers the enemies it has loaded and publishes their health. A client matches its
// copies to them by family and position and takes the host's health, so a death on the host is a death
// everywhere. Each peer reports the health its own hits took, and the other peers replay the native reaction.
// Drops follow the host: its drops become its shared items, and a client removes the ones its copy dropped.
// A bomb's owner reports the damage its blast did. Stasis on a copy stops every peer's copy until its caster's
// releases. The host's Blood Moon timer travels with the table, so every peer has the Blood Moon at the same midnight.

// A placed enemy keeps its map placement's HashId at +0x640 (1.9.0); a spawned one has 0 there.
enum { ENEMY_TRACKED = 64, ENEMY_DEATHS = 16, ENEMY_DEATH_ITEMS = 24, ENEMY_HEALTH_OFFSET = 0x848,
       ENEMY_PLACEMENT_OFFSET = 0x640, ENEMY_KILLED = 512, ENEMY_KILLED_RECENT = 4 };
// Enemies are tracked from 80 m and kept to 120 m. Molduga swims and throws players far, so it is tracked to 250 m, and
// so is a copy whose placement was killed elsewhere, which then dies before the player is near.
static const float enemy_scan_radius = 80.0f, enemy_keep_radius = 120.0f, enemy_far_radius = 250.0f,
    enemy_match_radius = 6.0f, enemy_drop_radius = 6.0f,
    enemy_weapon_radius = 2.5f, enemy_blast_radius = 10.0f;
static const uint64_t enemy_lost_ns = UINT64_C(1000000000), enemy_dead_ns = UINT64_C(3000000000),
    enemy_drop_ns = UINT64_C(8000000000), enemy_reaction_ns = UINT64_C(150000000),
    enemy_blast_ns = UINT64_C(1500000000), enemy_own_blast_ns = UINT64_C(600000000),
    enemy_stasis_grace_ns = UINT64_C(1000000000),
    enemy_stasis_limit_ns = UINT64_C(30000000000);

// Each enemy has one owner, the lowest peer that has it loaded: the host owns every enemy it scans, and a client owns
// one that no lower peer lists. The owner numbers it, publishes its health and applies every peer's hits. The other
// peers match their own copies to the owner's entry and take its health, so two clients far from the host still share
// their enemies. A client that finds a lower peer listing an enemy it owns hands it over.
static const uint64_t enemy_claim_ns = UINT64_C(1500000000), enemy_away_ns = UINT64_C(500000000);

// (1.9.0) An enemy's weapons: the actor's equipment (vtable +0x310) keeps six slots of 0x18 bytes from +8, each with a
// process link. A weapon that leaves the hands of a living enemy lies in this game until that enemy picks it up again,
// the player takes it or the enemy dies.
enum { ENEMY_WEAPONS = 6, ENEMY_WEAPON_SLOT = 0x18 };
typedef struct {
    ItemRef ref;
    char name[SWMP_ENEMY_ACTION_SIZE];
    bool held;
    float pos[3];         // where it last lay
} EnemyWeapon;

typedef struct {
    ItemRef ref;
    uint32_t family;
    uint32_t placement;   // its map placement's HashId, or 0 when spawned
    uint16_t id;          // the owner's number for it, zero while unmatched
    uint8_t authority;    // its owner, while id is set
    uint64_t unmatched_since;  // when a client's copy lost its match or was first seen without one
    bool copy;            // spawned here for a peer's spawned enemy: it follows that peer and is never owned here
    // Its actor, when this world spawned it (a Yiga ambush). While it is owned here, the other peers spawn a copy.
    char spawn_name[SWMP_ENEMY_ACTION_SIZE];
    uint64_t spawn_sent_at;
    int32_t health;       // the last health seen here or written
    float pos[3];
    int16_t yaw;
    uint64_t seen_at, died_at, hit_at;
    uint32_t hit_damage;  // health a local hit took, sent once its reaction is known
    uint8_t hit_reaction; // the reaction that hit played, once seen
    // The enemy's owner: health a peer's blast took from its copy here. The bomb's owner reports its own count, and
    // the enemy's owner applies only what goes beyond this.
    uint32_t blast_damage;
    uint64_t blast_at;
    uint8_t death;        // its EnemyDeath slot plus one, while that slot follows the body
    bool stasis_here;     // stopped by this peer's own Stasis, and reported
    bool stasis_remote;   // stopped here for a peer's Stasis
    uint64_t stasis_remote_at;  // when a peer's Stasis last stopped or released this copy
    uint8_t target_peer;  // the remote player this copy fights instead of this game's Link, plus one
    bool noticed_here;    // this copy's target is this game's Link
    uint64_t targeted_at, released_at;  // since when it is, and when it last was given back to him
    bool doubts;          // it only looks at him: he wears a monster's mask
    bool released;        // it has him as its target only because the peer it fought is gone
    uint8_t noticed_by;   // the last peer whose own copy noticed that peer's player, plus one
    uint64_t noticed_until, notice_set_at, notice_sent_at;
    uint64_t engaged_until[SWMP_MAX_PEERS];  // while that peer's own copy fights that peer (its notices)
    bool alerted;         // the alert hook reports this copy's player as found
    // Where the last notice's peer has its own copy (that peer plus one), and when it said so. A copy here that fights
    // that peer's player is pulled toward it.
    uint8_t owner_peer;
    float owner_pos[3], owner_velocity[3];  // the leader's last position and its speed between its last two notices
    uint64_t owner_at, followed_at, snapped_at;
    uint64_t apart_since;  // since when the pull has left it more than 3 m behind
    bool following;
    float notice_pos[3];  // where this copy was in its last notice
    char action[SWMP_ENEMY_ACTION_SIZE];  // this copy's last layer 0 state while it fights this game's Link
    char replay[SWMP_ENEMY_ACTION_SIZE];  // the leader's attack, played once this copy is close enough
    uint64_t replay_at;
    // Molduga never sets the target block: it hunts what its sand sense finds. It leads while it senses this game's
    // Link and follows otherwise, and is never set on a target.
    bool senses_only, hunting;
    // Where its owner's copy swims (the table), for the time it hunts no player.
    float idle_pos[3], idle_velocity[3];
    uint64_t idle_at;
    uint64_t hurt_at;     // when this game last took health from it
    EnemyWeapon weapons[ENEMY_WEAPONS];
    uint64_t sensed_at;   // when it last sensed this game's Link, or Link last hurt it
    // A Yiga given a remote player as its battle target escapes (Disappear) and is removed, so it fights only this
    // game's Link: no redirect, alert or notice. Its health, hits and death still sync.
    bool own_player_only;
    bool fooled_by_mask;  // a monster's mask can fool it
    bool revives;         // it comes back without a Blood Moon, so its kill is not remembered
    bool follows;         // it fights a remote player whose own copy leads it
    uint8_t shadow;       // its ENEMY_SHADOWS slot plus one, while it shows the leader's pose
} TrackedEnemy;

typedef struct {
    float pos[3];
    uint64_t until;
    // The items already near the body on the first scan after the death. Any other item that appears
    // there is a drop.
    ItemRef before[ENEMY_DEATH_ITEMS];
    unsigned before_count;
    ItemRef weapons[ENEMY_WEAPONS];  // the enemy's own weapons, in its hands or knocked out of them
    bool captured;
    bool share;           // the drops are watched: the enemy was synced
    bool own;             // its owner died here: publish them; otherwise remove them
    uint32_t family;
    uint16_t id;
} EnemyDeath;

// Camp weapons the map placed (a rack, the ground), which an alerted enemy may or may not pick up in each game. Their
// actors keep the placement, like an enemy. When the owner shares one as a drop, it sends the placement, and every
// other game removes that same weapon, wherever its copy lies. Otherwise each game keeps its own.
enum { PLACED_DROPS = 16 };
typedef struct {
    uint32_t placement;
    uint64_t until;
} PlacedDrop;
static PlacedDrop placed_drops[PLACED_DROPS];
static TrackedEnemy tracked_enemies[ENEMY_TRACKED];
static uint64_t enemy_actors[ENEMY_TRACKED];  // this update's actor for each tracked enemy, or zero
static EnemyDeath enemy_deaths[ENEMY_DEATHS];
static uint16_t next_enemy_id;
static uint8_t enemy_local_peer;
// The open world placements killed in any peer's game since the last Blood Moon. Every table carries the last few and
// the next part of the list, so a peer in a shrine, on a loading screen or not yet in the lobby learns them too. A game
// that was away when one died loads it alive: that copy dies natively, so the save, a camp's chest and the enemy's
// weapons end up as if it had died here. The list lasts as long as the lobby, across areas and loads.
static uint32_t killed_placements[ENEMY_KILLED];
static unsigned killed_next, killed_sent;
static uint64_t killed_generation, killed_sent_at;
static const uint64_t killed_part_ns = UINT64_C(250000000);  // tables go out every 100 ms: each part is in at least two
static bool enemies_published;

static bool enemy_owned(const TrackedEnemy *e) {
    return e->id && e->authority == enemy_local_peer;
}

// Enemies a peer's world spawns rather than loads from the map: the Yiga's ambushes. The other peers have no copy of
// their own, so they spawn one where the owner's is and it follows the owner's. The hideout's and the quest's Yiga are
// placed.
static bool enemy_spawnable(const char *name) {
    static const char *const names[] = {
        "Enemy_Assassin_Junior", "Enemy_Assassin_Junior_Npc_001", "Enemy_Assassin_Junior_Npc_002",
        "Enemy_Assassin_Middle", "Enemy_Assassin_Senior", "Enemy_Assassin_Shooter_Junior",
    };
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcmp(name, names[i])) return true;
    return false;
}

// A copy is spawned once the owner's spawn notice has been seen for 1 s without a copy here matching its entry,
// within 50 m. The notice repeats every 2 s and counts for 5 s. A copy whose owner stops listing it for 2 s is
// removed.
enum { ENEMY_SPAWN_NAMES = 8, ENEMY_SPAWNS = 4, ENEMY_SPAWN_TRIES = 3 };
static const uint64_t enemy_spawn_notice_ns = UINT64_C(2000000000), enemy_spawn_name_ns = UINT64_C(5000000000),
    enemy_spawn_wait_ns = UINT64_C(1000000000), enemy_spawn_retry_ns = UINT64_C(5000000000),
    enemy_spawn_gone_ns = UINT64_C(2000000000);
static const uint64_t enemy_traveler_ns = UINT64_C(5000000000);
static const float enemy_traveler_radius = 25.0f;
static const float enemy_spawn_radius = 50.0f, enemy_spawn_pending_radius = 5.0f;
typedef enum { ENEMY_SPAWN_FREE, ENEMY_SPAWN_REQUESTED, ENEMY_SPAWN_LIVE } EnemySpawnState;
typedef struct {
    uint8_t owner;
    uint16_t id;
    uint32_t family;
    char name[SWMP_ENEMY_ACTION_SIZE];
    uint64_t first_at, at, tried_at;  // first and last notice, last spawn
    uint8_t tries;
} EnemySpawnName;
typedef struct {
    EnemySpawnState state;
    uint8_t owner;
    uint16_t id;
    uint32_t family;
    float pos[3];
    uint64_t deadline, missing_since;
} EnemySpawn;
static struct {
    uint64_t storage;  // one actor slot per spawn
    EnemySpawnName names[ENEMY_SPAWN_NAMES];
    EnemySpawn spawns[ENEMY_SPAWNS];
    // The last copy spawned here: where, and until when a disguised traveler (Npc_Assassin_*) near it is removed. In the
    // owner's game that traveler turned into this Yiga.
    float traveler_pos[3];
    uint64_t traveler_until;
} enemy_spawns;
// Host: its Blood Moons this session, and whether its Blood Moon cutscene (Demo011_0) is playing.
// Client: the host's count last seen, once known.
static uint8_t blood_moons;
static bool blood_moon_playing, blood_moons_known;

// Enemies fight every player. Each copy picks its battle target natively, and that target is always this game's
// Link. When a remote Link is clearly nearer to the enemy, the target hook hands the copy that player's proxy
// instead, so every peer sees the enemy go after the same player. The damage stays native on that player's own
// game, where the same enemy fights that player. (1.9.0) The enemy's target block at +0xc48 keeps a process link at +8
// (unit, ID, acquired) and copies of the target's matrix and position; the AI resolves the link.
enum { ENEMY_TARGET_BLOCK = 0xc48, ENEMY_BLOCKED_OFFSET = 0xf4c, PROC_LINK_SIZE = 0x10 };
static const float enemy_target_radius = 30.0f, enemy_target_margin = 2.0f;
// A copy that keeps its player reports it with its position: every 250 ms while it moves (25 cm since the last
// report), and every second while it stands. The other peers keep setting their unaware copy on that player for 3 s
// after each report: native perception sees only this game's Link and lets a copy given a remote target calm down.
static const uint64_t enemy_notice_ns = UINT64_C(250000000), enemy_notice_idle_ns = UINT64_C(1000000000),
    enemy_notice_hold_ns = UINT64_C(3000000000), enemy_notice_retry_ns = UINT64_C(500000000);
static const float enemy_notice_move = 0.25f;
// The copy that fights its own player leads. Another peer's copy that fights that player is pulled toward the leader's
// position when it is more than 1.5 m away, on top of its own movement: at 4 m/s, or faster for a wider gap (a Lynel's
// charge), and moved there at once from 20 m. Without this, copies drift apart (each AI dodges and backsteps on its own), and a copy that drifts near its own
// player notices that player natively and splits from the fight.
static const float enemy_follow_slack = 1.5f, enemy_follow_rest = 1.0f, enemy_follow_speed = 4.0f,
    enemy_follow_snap = 20.0f, enemy_standing_slack = 3.0f;
static const uint64_t enemy_follow_stale_ns = UINT64_C(1500000000), enemy_follow_snap_ns = UINT64_C(2000000000),
    enemy_apart_ns = UINT64_C(3000000000), enemy_fooled_ns = UINT64_C(10000000000);
// The leader is placed ahead along its last speed (up to 0.5 s and 30 m/s): a Molduga swims several metres between two
// notices.
static const float enemy_follow_ahead = 0.5f, enemy_follow_top_speed = 30.0f;
static const uint64_t enemy_hunt_ns = UINT64_C(6000000000), enemy_sensed_ns = UINT64_C(1500000000),
    enemy_notice_settle_ns = UINT64_C(1500000000);
// The leader's attacks: each attack state it starts is played on the copies that follow it within 6 m, so every peer
// sees the same attack, not only the same position. The AI carries on from there, as after a replayed hit reaction.
// A copy farther away than that closes the gap four times as fast for half a second, then plays it.
static const float enemy_action_radius = 6.0f, enemy_replay_pull = 4.0f;
static const uint64_t enemy_replay_ns = UINT64_C(500000000);
// A weapon that leaves the enemy's hands within 1 s of a hit here was knocked out by it. One that disappears this close
// to Link was taken.
static const uint64_t enemy_disarm_ns = UINT64_C(1000000000);
static const float enemy_taken_radius = 3.0f;
typedef struct {
    _Atomic uint64_t enemy;  // the enemy actor, or zero
    _Atomic uint8_t peer;    // its target's peer
} EnemyRedirect;
static EnemyRedirect enemy_redirects[ENEMY_TRACKED];
// This game's Link's process unit while redirects run, and one process link per remote player's proxy (guest
// memory, so the native code can copy it).
static _Atomic uint64_t redirect_player_unit, proxy_links;
// The remote players' proxies while enemies sync. Enemy AI picks its engagement range, approach and attacks by the
// target's profile, so the profile hook makes these count as players.
static _Atomic uint64_t enemy_proxies[SWMP_MAX_PEERS];
// Copies whose peer's own copy noticed that peer's player while this copy has not noticed this game's Link, and that
// peer. Perception sees only this game's Link, so the alert hook reports the player as found (the alert action goes on
// to battle) and the candidate hook offers that peer's proxy to the target search (Lynels, Guardians).
static _Atomic uint64_t enemy_alerted[ENEMY_TRACKED];
static _Atomic uint8_t enemy_alerted_peer[ENEMY_TRACKED];

static void clear_enemy_redirects(void) {
    atomic_store(&redirect_player_unit, 0);
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) atomic_store(&enemy_proxies[peer], 0);
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        atomic_store(&enemy_redirects[i].enemy, 0);
        atomic_store(&enemy_alerted[i], 0);
    }
}

static void level_follow_reset(void);

RT_ON_RESET(multiplayer_enemies_reset) {
    clear_enemy_redirects();
    level_follow_reset();
    atomic_store(&proxy_links, 0);
    memset(tracked_enemies, 0, sizeof tracked_enemies);
    memset(enemy_actors, 0, sizeof enemy_actors);
    memset(enemy_deaths, 0, sizeof enemy_deaths);
    memset(&enemy_spawns, 0, sizeof enemy_spawns);
    memset(placed_drops, 0, sizeof placed_drops);
    next_enemy_id = 0;
    enemy_local_peer = 0;
    memset(killed_placements, 0, sizeof killed_placements);
    killed_next = killed_sent = 0;
    killed_generation = 0;
    enemies_published = false;
    blood_moons = 0;
    blood_moon_playing = blood_moons_known = false;
}

static bool placement_killed(uint32_t placement) {
    for (unsigned i = 0; placement && i < ENEMY_KILLED; i++)
        if (killed_placements[i] == placement) return true;
    return false;
}

static void note_killed_placement(uint32_t placement) {
    if (!placement || placement_killed(placement)) return;
    killed_placements[killed_next] = placement;
    killed_next = (killed_next + 1) % ENEMY_KILLED;
}

static void clear_killed_placements(void) {
    memset(killed_placements, 0, sizeof killed_placements);
    killed_next = killed_sent = 0;
}

// The last few kills, then the current part of the list.
static void publish_killed_placements(SwmpEnemyTable *out, uint64_t now) {
    unsigned next = killed_sent;
    for (unsigned i = 1; i <= ENEMY_KILLED_RECENT; i++) {
        uint32_t placement = killed_placements[(killed_next + ENEMY_KILLED - i) % ENEMY_KILLED];
        if (placement) out->killed[out->killed_count++] = placement;
    }
    for (unsigned i = 0; i < ENEMY_KILLED && out->killed_count < SWMP_ENEMY_KILLED_SLOTS; i++) {
        uint32_t placement = killed_placements[next];
        next = (next + 1) % ENEMY_KILLED;
        if (placement) out->killed[out->killed_count++] = placement;
    }
    if (now - killed_sent_at < killed_part_ns) return;
    killed_sent_at = now;
    killed_sent = next;
}

static void take_killed_placements(const SwmpHostEnemies *t, uint64_t now_ms) {
    // A peer that has not had this game's last Blood Moon still lists what it brought back.
    if (!t->received_at || now_ms - t->received_at >= SWMP_POSITION_TIMEOUT_MS ||
        t->table.blood_moons != blood_moons) return;
    for (unsigned i = 0; i < t->table.killed_count; i++) note_killed_placement(t->table.killed[i]);
}

static int32_t enemy_health(uint64_t actor, uint64_t heap_size) {
    return heap_object(actor, heap_size, ENEMY_HEALTH_OFFSET + 4) ? (int32_t)LD32(actor + ENEMY_HEALTH_OFFSET) : -1;
}

// Enemy_Bokoblin_Junior and Enemy_Bokoblin_Gold are one family: peers' saves can rank a placement differently.
// Pebblits are not Taluses.
static uint32_t enemy_family(const char *name) {
    char family[48];
    const char *second = strchr(name + 6, '_');
    if (!strncmp(name, "Enemy_Golem_Little", 18)) second = strchr(name + 12, '_');
    size_t n = second ? (size_t)(second - name) : strlen(name);
    if (n >= sizeof family) return 0;
    memcpy(family, name, n);
    family[n] = 0;
    return swmp_item_identity(family);
}

// Every actor's process unit is in one native list (1.9.0): its links at +0x10, its allocation ID at +0x40
// and the actor at +0x48. Walk it from Link's unit.
static void each_actor(uint64_t player, uint64_t heap_size,
                       void (*visit)(uint64_t actor, const char *name, void *context), void *context) {
    uint64_t unit = heap_object(player, heap_size, 0x70) ? LD64(player + 0x68) : 0;
    if (!heap_object(unit, heap_size, 0x50)) return;
    uint64_t start = unit + 0x10, node = start;
    for (unsigned n = 0; n < 16384; n++) {
        uint64_t u = node - 0x10;
        if (heap_object(u, heap_size, 0x50)) {
            uint64_t actor = LD64(u + 0x48);
            uint32_t id = LD32(u + 0x40);
            if (heap_object(actor, heap_size, 0x7c) && LD64(actor + 0x68) == u && LD32(actor + 0x60) == id) {
                const char *name = actor_name(actor, heap_size);
                if (name) visit(actor, name, context);
            }
        }
        uint64_t next = heap_object(node, heap_size, 0x10) ? LD64(node + 8) : 0;
        if (!next || next == start) break;
        node = next;
    }
}

typedef struct {
    Cpu *cpu;
    uint64_t now, heap_size, remote[SWMP_MAX_PEERS * SWMP_ITEM_SLOTS];
    unsigned remote_count;
    ItemRef keep[SWMP_GEAR_SLOTS + 1];  // Link's equipment and the actor in his hands
    float origin[3];
    bool drops, placed, open_world;
    uint64_t generation;
} EnemyScan;

static float distance_sq3(const float a[3], const float b[3]) {
    float d = 0;
    for (unsigned axis = 0; axis < 3; axis++) d += (a[axis] - b[axis]) * (a[axis] - b[axis]);
    return d;
}

static void actor_position(uint64_t actor, float pos[3]) {
    pos[0] = *(const float *)(uintptr_t)(actor + 0x398 + 12);
    pos[1] = *(const float *)(uintptr_t)(actor + 0x398 + 28);
    pos[2] = *(const float *)(uintptr_t)(actor + 0x398 + 44);
}

static uint64_t item_actor(ItemRef ref, uint64_t heap_size) {
    if (!ref.unit || !heap_object(ref.unit, heap_size, 0x50) || LD32(ref.unit + 0x40) != ref.id) return 0;
    uint64_t actor = LD64(ref.unit + 0x48);
    return heap_object(actor, heap_size, 0x3c8) && LD64(actor + 0x68) == ref.unit && LD8(actor + 0x64) == 1 ? actor : 0;
}

// Whether this weapon is a living enemy's: in its hands, or (unless held is set) knocked out of them.
static bool living_enemy_weapon(ItemRef ref, bool held) {
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        const TrackedEnemy *e = &tracked_enemies[i];
        for (unsigned k = 0; k < ENEMY_WEAPONS && e->ref.unit && e->health > 0; k++)
            if (same_item(e->weapons[k].ref, ref) && (e->weapons[k].held || !held)) return true;
    }
    return false;
}

static uint32_t actor_placement(uint64_t actor, uint64_t heap_size) {
    return heap_object(actor, heap_size, ENEMY_PLACEMENT_OFFSET + 4) ? LD32(actor + ENEMY_PLACEMENT_OFFSET) : 0;
}

static void note_placed_drop(const SwmpEnemyHit *hit, uint64_t now) {
    if (!hit->position_mm[0] || strncmp(hit->action, "Weapon_", 7)) return;
    unsigned slot = 0;
    for (unsigned i = 1; i < PLACED_DROPS; i++) if (placed_drops[i].until < placed_drops[slot].until) slot = i;
    placed_drops[slot] = (PlacedDrop){(uint32_t)hit->position_mm[0], now + enemy_drop_ns};
}

// This game's copy of a placed weapon that a peer shares now. Link keeps the one he holds, and so does a living enemy.
static void scan_placed_drop(EnemyScan *scan, uint64_t actor, const char *name) {
    uint32_t placement = strncmp(name, "Weapon_", 7) ? 0 : actor_placement(actor, scan->heap_size);
    if (!placement) return;
    for (unsigned i = 0; i < PLACED_DROPS; i++) {
        if (scan->now >= placed_drops[i].until || placed_drops[i].placement != placement) continue;
        ItemRef ref = item_ref(actor, scan->heap_size);
        for (unsigned k = 0; k < SWMP_GEAR_SLOTS + 1; k++) if (same_item(scan->keep[k], ref)) return;
        if (living_enemy_weapon(ref, true)) return;
        LOG("[multiplayer] removing placed %s (%08x), shared by a peer\n", name, placement);
        call(scan->cpu, g_site.mp_presence_delete, actor, 2, 0);
        placed_drops[i] = (PlacedDrop){0};
        return;
    }
}

// A drop from an enemy that died nearby: its owner shares it, the other peers remove their own copy.
static void scan_drop(EnemyScan *scan, uint64_t actor, const char *name) {
    bool weapon = !strncmp(name, "Weapon_", 7);
    if ((strncmp(name, "Item_", 5) && !weapon) || !swmp_romfs_gear_model(swmp_item_identity(name))) return;
    ItemRef ref = item_ref(actor, scan->heap_size);
    for (unsigned i = 0; i < SWMP_GEAR_SLOTS + 1; i++)
        if (same_item(scan->keep[i], ref)) return;
    for (unsigned i = 0; i < scan->remote_count; i++)
        if (scan->remote[i] == actor) return;  // a peer's shared item shown here
    // Another enemy that comes near the body keeps its weapons.
    if (weapon && living_enemy_weapon(ref, false)) return;
    float pos[3];
    actor_position(actor, pos);
    for (unsigned i = 0; i < ENEMY_DEATHS; i++) {
        EnemyDeath *death = &enemy_deaths[i];
        if (!death->until || scan->now >= death->until || !death->share) continue;
        float d = distance_sq3(pos, death->pos);
        bool own_weapon = false;
        for (unsigned k = 0; k < ENEMY_WEAPONS && weapon && !own_weapon; k++)
            own_weapon = same_item(death->weapons[k], ref);
        if (!own_weapon && d > enemy_drop_radius * enemy_drop_radius) continue;
        bool before = false;
        for (unsigned k = 0; k < death->before_count && !before; k++) before = same_item(death->before[k], ref);
        if (!death->captured) {
            if (!before && death->before_count < ENEMY_DEATH_ITEMS) death->before[death->before_count++] = ref;
            before = true;
        }
        // The enemy's own weapon was already there. Without the weapon sites, one right beside the body counts.
        if (before && !own_weapon &&
            (g_site.mp_enemy_drop_weapon || !weapon || d > enemy_weapon_radius * enemy_weapon_radius)) continue;
        if (death->own) {
            LocalItem *item = observe_item(ref, scan->now, false, false);
            if (item && !item->pose.model) {
                LOG("[multiplayer] sharing enemy drop %s\n", name);
                SwmpEnemyHit hit = {.family = death->family, .id = death->id, .owner = enemy_local_peer,
                                    .reaction = SWMP_ENEMY_REACTION_PLACED,
                                    .position_mm = {(int32_t)(weapon ? actor_placement(actor, scan->heap_size) : 0)}};
                snprintf(hit.action, sizeof hit.action, "%s", name);
                if (hit.position_mm[0]) swmp_m1_send_enemy_hit(scan->generation, &hit);
            }
        } else if (!weapon || !actor_placement(actor, scan->heap_size)) {
            LOG("[multiplayer] removing local enemy drop %s\n", name);
            call(scan->cpu, g_site.mp_presence_delete, actor, 2, 0);
        }
        return;
    }
}

static void scan_enemy(uint64_t actor, const char *name, void *context) {
    EnemyScan *scan = context;
    if (scan->placed) scan_placed_drop(scan, actor, name);
    if (scan->drops) scan_drop(scan, actor, name);
    if (scan->now < enemy_spawns.traveler_until && !strncmp(name, "Npc_Assassin_", 13) && !framepace_in_event() &&
        heap_object(actor, scan->heap_size, 0x3c8)) {
        float pos[3];
        actor_position(actor, pos);
        if (distance_sq3(pos, enemy_spawns.traveler_pos) > enemy_traveler_radius * enemy_traveler_radius) return;
        LOG("[multiplayer] removing %s: it ambushed a peer\n", name);
        call(scan->cpu, g_site.mp_presence_delete, actor, 2, 0);
        enemy_spawns.traveler_until = 0;
        return;
    }
    if (strncmp(name, "Enemy_", 6) || !heap_object(actor, scan->heap_size, 0x3c8)) return;
    // Overworld bosses (Hinox, Stalnox, Talus, Molduga, Lynel) are synced. The Divine Beasts' bosses and Ganon run
    // their own fight scripts around their health, and every peer has them alone.
    if (strstr(name, "SiteBoss") || strstr(name, "Ganon")) return;
    float pos[3];
    actor_position(actor, pos);
    if (!valid_position(pos)) return;
    float distance = distance_sq3(pos, scan->origin);
    if (distance > enemy_far_radius * enemy_far_radius) return;
    int32_t health = enemy_health(actor, scan->heap_size);
    if (health < 0 || health > UINT16_MAX) return;
    uint32_t placement = actor_placement(actor, scan->heap_size);
    bool distant = !strncmp(name, "Enemy_Sandworm", 14) || (scan->open_world && placement_killed(placement));
    ItemRef ref = item_ref(actor, scan->heap_size);
    TrackedEnemy *e = NULL, *free_slot = NULL;
    unsigned index = 0;
    for (unsigned i = 0; i < ENEMY_TRACKED && !e; i++) {
        if (same_item(tracked_enemies[i].ref, ref)) e = &tracked_enemies[i], index = i;
        else if (!tracked_enemies[i].ref.unit && !free_slot) free_slot = &tracked_enemies[i], index = i;
    }
    float radius = distant ? enemy_far_radius : e ? enemy_keep_radius : enemy_scan_radius;
    if (distance > radius * radius) return;
    if (!e) {
        // Projectiles and parts share the prefix. An enemy is first seen alive.
        uint32_t family = enemy_family(name);
        if (!free_slot || health <= 0 || !family || !animation_controller(actor, scan->heap_size)) return;
        e = free_slot;
        *e = (TrackedEnemy){.ref = ref, .family = family, .health = health,
                            .placement = placement,
                            .senses_only = !strncmp(name, "Enemy_Sandworm", 14),
                            .own_player_only = !strncmp(name, "Enemy_Assassin_", 15),
                            .fooled_by_mask = !strncmp(name, "Enemy_Bokoblin", 14) ||
                                !strncmp(name, "Enemy_Moriblin", 14) || !strncmp(name, "Enemy_Lizalfos", 14) ||
                                !strncmp(name, "Enemy_Lynel", 11),
                            // ActorInfo's revival tag: everything else in the open world waits for the Blood Moon.
                            .revives = !strncmp(name, "Enemy_Bee_", 10) || !strncmp(name, "Enemy_Dragon_", 13) ||
                                !strcmp(name, "Enemy_AirOctarock") || strstr(name, "_Azito_")};
        // The hideout's archers and others have the same names but are placed, so every world has its own.
        if (!placement && enemy_spawnable(name)) snprintf(e->spawn_name, sizeof e->spawn_name, "%s", name);
    }
    float matrix[12];
    memcpy(matrix, (const void *)(uintptr_t)(actor + 0x398), sizeof matrix);
    int16_t rotation[3];
    matrix_turns(matrix, 0, rotation);
    memcpy(e->pos, pos, sizeof e->pos);
    e->yaw = rotation[1];
    e->seen_at = scan->now;
    enemy_actors[index] = actor;
}

static TrackedEnemy *enemy_by_id(uint8_t owner, uint16_t id, uint32_t family, uint64_t *actor) {
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        if (e->ref.unit && e->id == id && e->authority == owner && e->family == family && enemy_actors[i]) {
            *actor = enemy_actors[i];
            return e;
        }
    }
    return NULL;
}

// Whether an actor counts as a player for the native profile check (any thread).
int rt_mp_proxy_is_player(uint64_t actor) {
#ifdef SW_MULTIPLAYER
    if (!actor) return 0;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++)
        if (atomic_load(&enemy_proxies[peer]) == actor) return 1;
#else
    (void)actor;
#endif
    return 0;
}

// Whether an enemy's alert action should find its player: a peer's copy of it noticed that peer's player (any
// thread).
int rt_mp_enemy_alerted(uint64_t actor) {
#ifdef SW_MULTIPLAYER
    if (!actor) return 0;
    for (unsigned i = 0; i < ENEMY_TRACKED; i++)
        if (atomic_load(&enemy_alerted[i]) == actor) return 1;
#else
    (void)actor;
#endif
    return 0;
}

// A remote player's proxy behind its process link here, or zero once the proxy is gone (any thread).
static uint64_t proxy_behind(uint64_t proxy_link) {
    uint64_t proxy_unit = LD64(proxy_link);
    // The proxy may have been deleted since the presence tick: the unit then holds another ID.
    if (!guest_range(proxy_unit, 0x50) || LD32(proxy_unit + 0x40) != LD32(proxy_link + 8)) return 0;
    uint64_t proxy = LD64(proxy_unit + 0x48);
    return guest_range(proxy, 0x3c8) && LD8(proxy + 0x64) == 1 ? proxy : 0;
}

// The player candidate of an alerted copy's target search (AI threads): the proxy of the peer whose copy noticed
// that peer's player, while this copy has no target or already has that one. The candidate holds a process link
// pointer, the target's matrix (+8) and its position (+0x38); a found one becomes the battle target.
int rt_mp_enemy_candidate(uint64_t ai, uint64_t candidate) {
#ifdef SW_MULTIPLAYER
    uint64_t links = atomic_load(&proxy_links);
    if (!links || !guest_range(ai, 0x10)) return 0;
    uint64_t actor = LD64(ai + 8);
    if (!actor) return 0;
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        if (atomic_load(&enemy_alerted[i]) != actor) continue;
        uint8_t peer = atomic_load(&enemy_alerted_peer[i]);
        if (peer >= SWMP_MAX_PEERS || !guest_range(candidate, 0x44)) return 0;
        uint64_t link = links + peer * PROC_LINK_SIZE, proxy = proxy_behind(link);
        if (!proxy) return 0;
        uint64_t current = LD64(actor + ENEMY_TARGET_BLOCK + 8);
        uint32_t id = LD32(actor + ENEMY_TARGET_BLOCK + 16);
        bool live = current && id != UINT32_MAX && guest_range(current, 0x50) && LD32(current + 0x40) == id;
        if (live && current != LD64(link)) return 0;
        ST64(candidate, link);
        memcpy((void *)(uintptr_t)(candidate + 8), (const void *)(uintptr_t)(proxy + 0x398), 0x30);
        ST32(candidate + 0x38, LD32(proxy + 0x3a4));
        ST32(candidate + 0x3c, LD32(proxy + 0x3b4));
        ST32(candidate + 0x40, LD32(proxy + 0x3c4));
        return 1;
    }
#else
    (void)ai;
    (void)candidate;
#endif
    return 0;
}

// Whether an enemy sees its battle target (target block; AI threads). Awareness holds only this game's Link, so a copy
// lost a remote Link as soon as he left its view, searched, was set on him again and lost him again. While that
// player's own copy fights him (the redirect or the alert), this one sees him too.
int rt_mp_enemy_sees_target(uint64_t block) {
#ifdef SW_MULTIPLAYER
    uint64_t links = atomic_load(&proxy_links);
    if (!links || !guest_range(block, 0x20)) return 0;
    uint64_t unit = LD64(block + 8), actor = block - ENEMY_TARGET_BLOCK;
    if (!unit) return 0;
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        uint8_t peer;
        if (atomic_load(&enemy_redirects[i].enemy) == actor) peer = atomic_load(&enemy_redirects[i].peer);
        else if (atomic_load(&enemy_alerted[i]) == actor) peer = atomic_load(&enemy_alerted_peer[i]);
        else continue;
        return peer < SWMP_MAX_PEERS && LD64(links + peer * PROC_LINK_SIZE) == unit;
    }
#else
    (void)block;
#endif
    return 0;
}

// (1.9.0) An enemy counts the frames its way is blocked, and from 60 on it gives up on a player as soon as it notices
// them. It then calms down natively and the count starts over. A copy is set on its remote player again at once, so
// that player needs a new count, or the copy gives up several times a second and never fights.
static void new_remote_target(uint64_t enemy, uint64_t link) {
    uint64_t block = enemy + ENEMY_TARGET_BLOCK;
    if (LD64(block + 8) != LD64(link) || LD32(block + 16) != LD32(link + 8)) ST32(enemy + ENEMY_BLOCKED_OFFSET, 0);
}

// Runs on the AI's threads: reads only the redirect table and the guest links.
void rt_mp_enemy_target(Cpu *cpu) {
#ifdef SW_MULTIPLAYER
    uint64_t unit = atomic_load(&redirect_player_unit), links = atomic_load(&proxy_links), link = cpu->x[1];
    if (!unit || !links || !guest_range(link, PROC_LINK_SIZE)) return;
    uint64_t enemy = cpu->x[0] - ENEMY_TARGET_BLOCK;
    if (link >= links && link < links + SWMP_MAX_PEERS * PROC_LINK_SIZE) {
        new_remote_target(enemy, link);
        return;
    }
    if (LD64(link) != unit) return;
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        if (atomic_load(&enemy_redirects[i].enemy) != enemy) continue;
        uint8_t peer = atomic_load(&enemy_redirects[i].peer);
        if (peer >= SWMP_MAX_PEERS) return;
        uint64_t proxy_link = links + peer * PROC_LINK_SIZE, proxy = proxy_behind(proxy_link);
        if (!proxy) return;
        new_remote_target(enemy, proxy_link);
        cpu->x[1] = proxy_link;
        cpu->x[2] = proxy + 0x398;
        cpu->x[3] = 0;  // the native code takes the position from the link
        return;
    }
#else
    (void)cpu;
#endif
}

// The AI sets the target only when it finds the enemy's target is not the one it expects, so a changed choice is
// set here through the native function. The AI's own corrections then pass through the hook.
static void set_enemy_target(Cpu *cpu, uint64_t actor, uint64_t link, uint64_t target) {
    Cpu c = *cpu;
    c.x[0] = actor + ENEMY_TARGET_BLOCK;
    c.x[1] = link;
    c.x[2] = target + 0x398;
    c.x[3] = 0;
    guest_call(&c, g_site.mp_enemy_target);
}

static bool enemy_stopped(uint64_t actor);

// (1.9.0) Whether an enemy has found this unit. Its awareness (+0x550) keeps a table per sense: +0x260 sight, +0x268
// (Molduga's sand sense) and +0x278. A table holds its entry count at +8 and the entry pointers at +0x10; an entry keeps
// the sensed actor's unit at +8 and its level at +0xa0 (2 = found).
static bool enemy_senses(uint64_t actor, uint64_t unit, uint64_t heap_size) {
    uint64_t aware = heap_object(actor, heap_size, 0x558) ? LD64(actor + 0x550) : 0;
    if (!heap_object(aware, heap_size, 0x280)) return false;
    for (uint64_t off = 0x260; off <= 0x278; off += 8) {
        uint64_t table = LD64(aware + off);
        if (!heap_object(table, heap_size, 0x18)) continue;
        uint32_t count = LD32(table + 8);
        uint64_t entries = LD64(table + 0x10);
        for (uint32_t i = 0; i < count && i < 32 && heap_object(entries, heap_size, 8 * (i + 1)); i++) {
            uint64_t entry = LD64(entries + 8 * i);
            if (heap_object(entry, heap_size, 0xa4) && LD64(entry + 8) == unit && LD32(entry + 0xa0) >= 2) return true;
        }
    }
    return false;
}

// (1.9.0) Battle actions hold bit 25 of the actor flags.
static bool enemy_battles(uint64_t actor) {
    return LD32(actor + 0x518) >> 25 & 1;
}

static bool enemy_sensed(const TrackedEnemy *e, uint64_t now) {
    return e->sensed_at && now - e->sensed_at < enemy_sensed_ns;
}

// Link wears a mask that fools this enemy, and he has not hurt it lately: another player's fight with it goes first.
static bool enemy_fooled(const TrackedEnemy *e, uint64_t now) {
    return local_armor.monster_mask && e->fooled_by_mask && (!e->hurt_at || now - e->hurt_at >= enemy_fooled_ns);
}

// Pull a copy that fights a remote player toward that player's own copy. The native matrix setter moves the physics
// body with the actor, and the motion is kept so the AI's own movement carries on.
static void follow_enemy(Cpu *source, TrackedEnemy *e, uint64_t actor, bool standing, uint64_t now) {
    // The pull is level, so a leader in the air (a jump, Molduga's leap) does not lift this copy; a snap is not.
    float ahead = (now - e->owner_at) / 1e9f, delta[3];
    if (ahead > enemy_follow_ahead) ahead = enemy_follow_ahead;
    for (unsigned axis = 0; axis < 3; axis++)
        delta[axis] = e->owner_pos[axis] + e->owner_velocity[axis] * ahead - e->pos[axis];
    float level = sqrtf(delta[0] * delta[0] + delta[2] * delta[2]);
    float distance = sqrtf(level * level + delta[1] * delta[1]);
    float dt = e->followed_at ? (now - e->followed_at) / 1e9f : 0;
    e->followed_at = now;
    if (distance <= enemy_standing_slack) e->apart_since = 0;
    else if (!e->apart_since) e->apart_since = now;
    // Feet that slide are plain to see. A copy that stands keeps a small gap until it moves by itself.
    if (standing && distance <= enemy_standing_slack && !e->replay[0]) return;
    bool following = e->senses_only || distance > (e->following ? enemy_follow_rest : enemy_follow_slack);
    if (following != e->following)
        LOG("[multiplayer] enemy %u %s peer %u's copy (%.1f m)\n", e->id, following ? "follows" : "caught up with",
            e->owner_peer - 1, distance);
    e->following = following;
    if (!following) return;
    // The gap closes at its own size per second, so a wide one closes about as fast as a narrow one.
    float speed = distance > enemy_follow_speed ? distance : enemy_follow_speed;
    if (e->replay[0]) speed *= enemy_replay_pull;
    float rest = e->senses_only ? 0 : standing && !e->replay[0] ? enemy_standing_slack : enemy_follow_rest;
    float step = distance - rest, limit = speed * (dt > 0.1f ? 0.1f : dt);
    // A snap at most every 2 s: a copy whose own AI keeps swimming away is pulled instead of moved again and again.
    bool snap = distance >= enemy_follow_snap && (!e->snapped_at || now - e->snapped_at >= enemy_follow_snap_ns);
    // The pull closes any gap well within 3 s, unless something stands in the way.
    snap |= e->apart_since && now - e->apart_since >= enemy_apart_ns;
    if (e->senses_only) {
        // Molduga swims under the sand and its own AI hunts this game's Link, so it is kept on the leader's path.
        snap = false;
        limit = level;
    }
    if (snap) {
        e->snapped_at = now;
        e->apart_since = 0;
    }
    if (snap) LOG("[multiplayer] enemy %u moved to peer %u's copy (%.1f m)\n", e->id, e->owner_peer - 1, distance);
    else {
        if (step > limit) step = limit;
        delta[1] = 0;
        if (level <= rest + 0.01f) return;  // only height apart
        if (step > level - rest) step = level - rest;
        distance = level;
    }
    if (step <= 0) return;
    Cpu cpu = *source;
    cpu.sp -= 0x40;
    float matrix[12];
    memcpy(matrix, (const void *)(uintptr_t)(actor + 0x398), sizeof matrix);
    for (unsigned axis = 0; axis < 3; axis++) {
        float move = delta[axis] * step / distance;
        matrix[axis * 4 + 3] += move;
        e->pos[axis] += move;
    }
    memcpy((void *)(uintptr_t)(cpu.sp + 0x10), matrix, sizeof matrix);
    publish_matrix(&cpu, actor, false);
}

// A Molduga that hunts no player swims by itself in every game, and two copies could be 100 m apart when the next hunt
// began. Until then it stays with its owner's copy, which always swims, unless it is too far from its player and the
// game has stopped it.
static void follow_idle_enemy(Cpu *cpu, TrackedEnemy *e, uint64_t actor, const float pos[3], uint64_t now) {
    if (memcmp(pos, e->idle_pos, sizeof e->idle_pos)) {
        float dt = e->idle_at ? (now - e->idle_at) / 1e9f : 0;
        for (unsigned axis = 0; axis < 3; axis++)
            e->idle_velocity[axis] = dt > 0.05f && dt < 1.5f ? (pos[axis] - e->idle_pos[axis]) / dt : 0;
        memcpy(e->idle_pos, pos, sizeof e->idle_pos);
        e->idle_at = now;
    }
    if (now - e->idle_at >= enemy_follow_stale_ns || e->noticed_here || e->hunting || e->stasis_remote ||
        (e->owner_peer && now - e->owner_at < enemy_follow_stale_ns) || enemy_stopped(actor)) return;
    TrackedEnemy idle = *e;
    memcpy(idle.owner_pos, e->idle_pos, sizeof idle.owner_pos);
    memcpy(idle.owner_velocity, e->idle_velocity, sizeof idle.owner_velocity);
    idle.owner_at = e->idle_at;
    idle.following = true;
    follow_enemy(cpu, &idle, actor, false, now);
    memcpy(e->pos, idle.pos, sizeof e->pos);
}

// Point each tracked enemy at the nearest player: this game's Link, or a remote Link nearer by the margin.
static void update_enemy_targets(Cpu *cpu, uint64_t player, const float origin[3], const SwmpM1Roster *roster,
                                 uint64_t now) {
    if (!g_site.mp_enemy_target || !g_site.mp_enemy_target_link || !g_site.player_info) return;
    uint64_t links = atomic_load(&proxy_links);
    if (!links) {
        links = (uintptr_t)hle_alloc(SWMP_MAX_PEERS * PROC_LINK_SIZE);
        if (!links) return;
        memset((void *)(uintptr_t)links, 0, SWMP_MAX_PEERS * PROC_LINK_SIZE);
        atomic_store(&proxy_links, links);
    }
    float proxy_pos[SWMP_MAX_PEERS][3];
    uint64_t proxies[SWMP_MAX_PEERS] = {0};
    bool shown[SWMP_MAX_PEERS] = {0};
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        uint64_t link = links + peer * PROC_LINK_SIZE, actor = 0;
        const Placeholder *slot = &slots[peer];
        if (storage && slot->retained && slot->visible && slot->proxy) {
            uint64_t addr = storage + peer * SLOT_SIZE;
            actor = resolve(cpu, addr);
            call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            if (actor && (LD8(actor + 0x64) != 1 || (LD32(actor + 0x78) & 1))) actor = 0;
        }
        // A process link without a reference (acquired = 0): the target block copies only the unit and the ID.
        ST64(link, actor ? LD64(actor + 0x68) : 0);
        ST32(link + 8, actor ? LD32(actor + 0x60) : UINT32_MAX);
        ST8(link + 12, 0);
        atomic_store(&enemy_proxies[peer], actor);
        if (!actor) continue;
        actor_position(actor, proxy_pos[peer]);
        shown[peer] = valid_position(proxy_pos[peer]);
        proxies[peer] = actor;
    }
    uint64_t player_unit = LD64(player + 0x68), player_link = LD64(g_site.player_info) + 0x68;
    if (LD64(player_link) != player_unit) return;
    atomic_store(&redirect_player_unit, player_unit);
    uint64_t heap_size = kernel_heap_size();
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        uint8_t target = 0;
        bool unseen = false;
        if (e->ref.unit && enemy_actors[i] && e->health > 0 && !e->senses_only && !e->own_player_only) {
            // An alerted copy's AI goes for this game's Link whether or not it found him. Until it does, it stays with
            // the peer that alerted it. Otherwise its false notice would alert that peer's copy in turn, without end.
            if (enemy_senses(enemy_actors[i], player_unit, heap_size)) e->sensed_at = now;
            uint8_t by = now < e->noticed_until ? e->noticed_by : 0;
            unseen = by && proxies[by - 1] && !e->noticed_here && (e->doubts || !enemy_sensed(e, now));
            // The current target keeps the enemy unless another player is nearer by the margin, so it does not
            // flicker between two.
            float best = e->doubts || enemy_fooled(e, now) ? INFINITY :
                sqrtf(distance_sq3(e->pos, origin)) - (e->target_peer ? 0 : enemy_target_margin);
            for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
                // Only a player whose own copy fights them, so every peer's copy goes after the same player.
                if (!shown[peer] || now >= e->engaged_until[peer]) continue;
                float d = sqrtf(distance_sq3(e->pos, proxy_pos[peer]));
                if (d > enemy_target_radius) continue;
                d -= e->target_peer == peer + 1 ? enemy_target_margin : 0;
                if (d < best) best = d, target = (uint8_t)(peer + 1);
            }
            if (unseen && !target) target = by;
        }
        if (target != e->target_peer) {
            if (e->ref.unit && target) LOG("[multiplayer] enemy %u now targets peer %u\n", e->id, target - 1);
            else if (e->ref.unit) LOG("[multiplayer] enemy %u now targets this player\n", e->id);
            e->target_peer = target;
        }
        if (target) {
            atomic_store(&enemy_redirects[i].peer, (uint8_t)(target - 1));
            atomic_store(&enemy_redirects[i].enemy, enemy_actors[i]);
        } else {
            atomic_store(&enemy_redirects[i].enemy, 0);
        }
        atomic_store(&enemy_alerted[i], 0);
        if (!enemy_actors[i] || e->health <= 0) continue;
        // Only an enemy of the class with the target block, and only a target that is a player: the enemy may be
        // after something else (a horse, bait).
        uint64_t actor = enemy_actors[i];
        if (call(cpu, g_site.mp_enemy_target_link, actor, 0, 0) != actor + ENEMY_TARGET_BLOCK + 8) continue;
        uint64_t current = LD64(actor + ENEMY_TARGET_BLOCK + 8);
        // A proxy that was removed leaves its link here. The enemy then idles as if it had won, until it gets a target.
        uint32_t current_id = LD32(actor + ENEMY_TARGET_BLOCK + 16);
        bool target_valid = current && current_id != UINT32_MAX && heap_object(current, heap_size, 0x50) &&
            LD32(current + 0x40) == current_id && LD64(current + 0x48);
        // Perception is native and sees only this game's Link. When this copy notices this player, the other peers
        // set their copy on this player's proxy, and when a peer's copy noticed its player, an unaware copy here goes
        // after that player.
        // Molduga hunts one player at a time. Its sense of this game's Link comes and goes during a hunt, so it counts
        // for 1.5 s. Every copy that senses its own player reports it; the lowest such peer leads and the others
        // follow it (the leader's reports are the only ones kept while they are recent).
        bool targeted = target_valid && current == player_unit;
        uint64_t controller = animation_controller(actor, heap_size);
        const char *state = controller ? animation_state(cpu, controller, 0, 0) : NULL;
        // A masked Link is found and targeted, and then the enemy only doubts him (Doubt, Wait). That is no notice: the
        // other peers' copies would attack him. A fight shows at once; an enemy without that bit gets a moment to doubt.
        if (!targeted) e->targeted_at = 0;
        else if (!e->targeted_at) e->targeted_at = now;
        // An enemy that came from another player's fight keeps the bit while it doubts him.
        bool doubting = state && !strncmp(state, "Doubt", 5);
        if (!targeted || (enemy_battles(actor) && !(doubting && enemy_fooled(e, now)))) e->doubts = false;
        else if (doubting) e->doubts = true;
        if ((!target_valid && now - e->released_at >= enemy_notice_retry_ns) || enemy_sensed(e, now))
            e->released = false;
        // It can walk up to a masked Link, or watch him from a lookout, for a long time. The enemies a mask fools always
        // set that bit in a fight.
        bool settled = e->noticed_here || enemy_battles(actor) || (!(local_armor.monster_mask && e->fooled_by_mask) &&
            now - e->targeted_at >= enemy_notice_settle_ns);
        bool noticed = targeted && settled && !unseen && !e->doubts && !e->released;
        bool reports = noticed;
        if (e->senses_only) {
            if (enemy_senses(actor, player_unit, heap_size)) e->sensed_at = now;
            // The sense drops once it lunges (its AI keeps the prey's position), so the hunt states keep the claim.
            bool hunting = state && (!strcmp(state, "SwimFast") || strstr(state, "Attack"));
            uint64_t since = e->sensed_at ? now - e->sensed_at : UINT64_MAX;
            // A hunt that began with the sense goes on until it ends: its last lunge can come much later.
            e->hunting = hunting && (since < enemy_hunt_ns || e->hunting);
            reports = since < enemy_follow_stale_ns || e->hunting;
            bool lower = e->owner_peer && e->owner_peer - 1 < roster->local_peer &&
                now - e->owner_at < enemy_follow_stale_ns;
            noticed = reports && !lower;
        }
        if (noticed && !e->noticed_here) LOG("[multiplayer] enemy %u noticed this player\n", e->id);
        if (!noticed) e->action[0] = 0;
        if (reports && e->id && !e->own_player_only) {
            bool moved = distance_sq3(e->pos, e->notice_pos) >= enemy_notice_move * enemy_notice_move;
            uint64_t since = now - e->notice_sent_at;
            if (since >= enemy_notice_idle_ns || (moved && since >= enemy_notice_ns)) {
                SwmpEnemyHit hit = {.family = e->family, .id = e->id, .owner = e->authority,
                                    .reaction = SWMP_ENEMY_REACTION_NOTICE};
                for (unsigned axis = 0; axis < 3; axis++) hit.position_mm[axis] = (int32_t)lroundf(e->pos[axis] * 1000);
                if (swmp_m1_send_enemy_hit(roster->lobby_generation, &hit)) {
                    e->notice_sent_at = now;
                    memcpy(e->notice_pos, e->pos, sizeof e->notice_pos);
                }
            }
            // Each attack state it starts goes to the copies that follow it.
            if (noticed && state && strcmp(state, e->action) && strlen(state) < SWMP_ENEMY_ACTION_SIZE) {
                SwmpEnemyHit hit = {.family = e->family, .id = e->id, .owner = e->authority,
                                    .reaction = SWMP_ENEMY_REACTION_ACTION};
                snprintf(hit.action, sizeof hit.action, "%s", state);
                bool attack = strstr(state, "Attack") != NULL;
                if (!attack || swmp_m1_send_enemy_hit(roster->lobby_generation, &hit))
                    snprintf(e->action, sizeof e->action, "%s", state);
            }
        }
        e->noticed_here = noticed;
        // A copy that fights a remote player follows that player's own copy. Molduga follows the leader whenever it is
        // not hunting this game's Link itself.
        uint8_t owner = e->owner_peer;
        uint64_t owner_proxy = owner ? proxies[owner - 1] : 0;
        bool on_owner = owner_proxy && (e->senses_only || (target_valid && current == LD64(owner_proxy + 0x68)));
        bool follow = !noticed && on_owner && now - e->owner_at < enemy_follow_stale_ns && !e->stasis_remote &&
            !enemy_stopped(actor);
        static const char *const standing_states[] = {"BattleWait", "Wait", "Guard", "Turn", "GuardTurn", "Noise", "Cry"};
        bool standing = false;
        for (unsigned k = 0; k < sizeof standing_states / sizeof *standing_states && state && !e->senses_only; k++)
            standing |= !strcmp(state, standing_states[k]);
        e->follows = follow;
        if (follow && !e->shadow) follow_enemy(cpu, e, actor, standing, now);
        else if (e->following && !follow) {
            LOG("[multiplayer] enemy %u stopped following peer %u's copy (%s)\n", e->id, owner - 1,
                noticed ? "noticed this player" : !on_owner ? "other target" :
                now - e->owner_at >= enemy_follow_stale_ns ? "no recent notice" : "stopped");
            e->following = false;
        }
        if (!follow || e->shadow) e->followed_at = e->apart_since = 0;
        if (e->replay[0] && e->shadow) e->replay[0] = 0;  // the leader's pose shows it
        if (e->replay[0]) {
            // Close enough for the attack to land in the same place. A sleeping copy wakes up first.
            bool in_reach = distance_sq3(e->pos, e->owner_pos) <= enemy_action_radius * enemy_action_radius;
            if (noticed || e->stasis_remote || enemy_stopped(actor) || now - e->replay_at >= enemy_replay_ns ||
                (state && (!strcmp(state, e->replay) || !strncmp(state, "Sleep", 5) || !strcmp(state, "GetUp")))) {
                e->replay[0] = 0;
            } else if (in_reach) {
                if (state && play_animation(cpu, actor, e->replay, -1, -1))
                    LOG("[multiplayer] enemy %u plays peer %u's %s\n", e->id, owner - 1, e->replay);
                e->replay[0] = 0;
            }
        }
        uint8_t by = e->noticed_by;
        bool alerted = !e->senses_only && !e->own_player_only && by && now < e->noticed_until && !noticed &&
            proxies[by - 1];
        if (alerted != e->alerted)
            LOG("[multiplayer] enemy %u %s for peer %u\n", e->id, alerted ? "alerted" : "no longer alerted", by - 1);
        e->alerted = alerted;
        if (alerted) atomic_store(&enemy_alerted_peer[i], (uint8_t)(by - 1));
        atomic_store(&enemy_alerted[i], alerted ? actor : 0);
        if (e->senses_only) continue;
        if (by && now < e->noticed_until && !target_valid && proxies[by - 1] && !e->own_player_only &&
            now - e->notice_set_at >= enemy_notice_retry_ns) {
            if (!e->notice_set_at)
                LOG("[multiplayer] enemy %u set on peer %u, whose own copy noticed that player\n", e->id, by - 1);
            e->notice_set_at = now;
            set_enemy_target(cpu, actor, links + (by - 1) * PROC_LINK_SIZE, proxies[by - 1]);
            continue;
        }
        uint64_t want = target ? LD64(links + (target - 1) * PROC_LINK_SIZE) : player_unit;
        bool on_player = current == player_unit;
        for (uint8_t peer = 0; peer < SWMP_MAX_PEERS && !on_player; peer++)
            on_player = proxies[peer] && current == LD64(proxies[peer] + 0x68);
        if (!on_player || current == want) continue;
        if (target) set_enemy_target(cpu, actor, links + (target - 1) * PROC_LINK_SIZE, proxies[target - 1]);
        else {
            // Once the peer it fought is gone, it goes back to this game's Link. If it has not found him, it searches
            // and calms down natively, and that is no notice.
            e->released = !enemy_sensed(e, now);
            e->released_at = now;
            set_enemy_target(cpu, actor, player_link, player);
        }
    }
}

// The weapons in an enemy's hands now, one per slot.
static bool enemy_weapons(Cpu *cpu, uint64_t actor, uint64_t heap_size, ItemRef out[ENEMY_WEAPONS]) {
    if (!g_site.mp_enemy_drop_weapon || !g_site.mp_enemy_target_link ||
        call(cpu, g_site.mp_enemy_target_link, actor, 0, 0) != actor + ENEMY_TARGET_BLOCK + 8) return false;
    uint64_t equipment = call(cpu, LD64(LD64(actor) + 0x310), actor, 0, 0);
    if (!heap_object(equipment, heap_size, 8 + ENEMY_WEAPONS * ENEMY_WEAPON_SLOT)) return false;
    for (unsigned i = 0; i < ENEMY_WEAPONS; i++) {
        uint64_t slot = equipment + 8 + i * ENEMY_WEAPON_SLOT;
        ItemRef ref = {.unit = LD64(slot), .id = LD32(slot + 8)};
        out[i] = item_actor(ref, heap_size) ? ref : (ItemRef){0};
    }
    return true;
}

static void send_enemy_weapon(const TrackedEnemy *e, uint8_t reaction, const char *name, uint64_t generation) {
    SwmpEnemyHit hit = {.family = e->family, .id = e->id, .owner = e->authority, .reaction = reaction};
    snprintf(hit.action, sizeof hit.action, "%s", name);
    if (e->id && swmp_m1_send_enemy_hit(generation, &hit))
        LOG("[multiplayer] enemy %u %s %s here\n", e->id,
            reaction == SWMP_ENEMY_REACTION_DISARM ? "lost" : "had taken", name);
}

static void update_enemy_weapons(Cpu *cpu, TrackedEnemy *e, uint64_t actor, const ItemRef equipped[SWMP_GEAR_SLOTS],
                                 const float origin[3], uint64_t generation, uint64_t heap_size, uint64_t now) {
    ItemRef held[ENEMY_WEAPONS];
    if (e->health <= 0 || !enemy_weapons(cpu, actor, heap_size, held)) return;
    for (unsigned i = 0; i < ENEMY_WEAPONS; i++) {
        EnemyWeapon *w = &e->weapons[i];
        if (held[i].unit) {
            if (!same_item(w->ref, held[i])) {
                const char *name = actor_name(item_actor(held[i], heap_size), heap_size);
                *w = (EnemyWeapon){.ref = held[i]};
                if (name && strlen(name) < sizeof w->name) snprintf(w->name, sizeof w->name, "%s", name);
            }
            w->held = true;
            continue;
        }
        if (!w->ref.unit) continue;
        uint64_t weapon = item_actor(w->ref, heap_size);
        if (w->held) {
            w->held = false;
            memcpy(w->pos, e->pos, sizeof w->pos);
            if (weapon && w->name[0] && e->hurt_at && now - e->hurt_at < enemy_disarm_ns)
                send_enemy_weapon(e, SWMP_ENEMY_REACTION_DISARM, w->name, generation);
        }
        if (weapon && !equipment_contains(equipped, w->ref)) {
            actor_position(weapon, w->pos);
            continue;
        }
        if (w->name[0] && distance_sq3(w->pos, origin) <= enemy_taken_radius * enemy_taken_radius)
            send_enemy_weapon(e, SWMP_ENEMY_REACTION_TAKEN, w->name, generation);
        *w = (EnemyWeapon){0};
    }
}

// A peer knocked a weapon out of its copy's hands: this copy drops its own the native way and can pick it up again. A
// peer took it: this game's goes.
static void apply_enemy_weapon(Cpu *source, TrackedEnemy *e, uint64_t actor, const SwmpEnemyHit *hit,
                               uint64_t heap_size) {
    bool taken = hit->reaction == SWMP_ENEMY_REACTION_TAKEN;
    unsigned slot = ENEMY_WEAPONS;
    for (unsigned i = 0; i < ENEMY_WEAPONS; i++) {
        const EnemyWeapon *w = &e->weapons[i];
        // A taken one lies on the ground here as well, unless this copy already picked it up again.
        if (w->ref.unit && !strcmp(w->name, hit->action) && (taken ? slot == ENEMY_WEAPONS || !w->held : w->held))
            slot = i;
    }
    if (slot == ENEMY_WEAPONS) return;
    EnemyWeapon *w = &e->weapons[slot];
    uint64_t weapon = item_actor(w->ref, heap_size);
    if (!weapon || (!w->held && living_enemy_weapon(w->ref, true))) return;
    LOG("[multiplayer] enemy %u %s %s (peer %u)\n", e->id, taken ? "had taken" : "drops", w->name, hit->attacker);
    if (taken) {
        call(source, g_site.mp_presence_delete, weapon, 2, 0);
        *w = (EnemyWeapon){0};
        return;
    }
    if (!g_site.mp_enemy_drop_info) return;
    Cpu cpu = *source;
    cpu.sp -= 0x30;
    const float velocity[3] = {0, 0.1f, 0};  // m per 30 Hz frame
    memcpy((void *)(uintptr_t)(cpu.sp + 0x20), velocity, sizeof velocity);
    ST64(cpu.sp + 0x10, g_site.mp_enemy_drop_info + 0x10);
    ST64(cpu.sp + 0x18, 0);
    cpu.x[0] = actor;
    cpu.x[1] = cpu.sp + 0x20;
    cpu.x[2] = slot;
    cpu.x[3] = 1;
    cpu.x[4] = 0;
    cpu.x[5] = cpu.sp + 0x10;
    cpu.x[6] = 0;
    guest_call(&cpu, g_site.mp_enemy_drop_weapon);
}

static void play_enemy_reaction(Cpu *cpu, uint64_t actor, uint8_t reaction) {
    if (reaction == SWMP_ENEMY_REACTION_SMALL) play_animation(cpu, actor, "SmallDamage", -1, -1);
    else if (reaction == SWMP_ENEMY_REACTION_BLOWN) play_animation(cpu, actor, "BlownOff", -1, -1);
}

// Stasis (1.9.0): the rune sends the enemy 0x03000003 to stop it and 0x03000004 (argument 1) to release it, and the
// enemy holds bit 6 of its actor flags (+0x518) while it is stopped. A peer's Stasis reaches this copy through the same
// messages, sent from the Cryonis manager's messenger (+0x90).
static bool enemy_stopped(uint64_t actor) {
    return LD8(actor + 0x518) & 0x40;
}

static bool send_enemy_stasis(Cpu *source, uint64_t actor, bool stop) {
    if (!g_site.mp_actor_message || !g_site.mp_icemaker_manager) return false;
    uint64_t heap_size = kernel_heap_size(), manager = LD64(g_site.mp_icemaker_manager);
    uint64_t receiver = heap_object(actor, heap_size, 0x5f8) ? LD64(actor + 0x5f0) : 0;
    if (!heap_object(manager, heap_size, 0x190) || !heap_object(receiver, heap_size, 8)) return false;
    Cpu cpu = *source;
    cpu.sp -= 0x20;
    ST32(cpu.sp + 0x10, stop ? UINT32_C(0x03000003) : UINT32_C(0x03000004));
    cpu.x[0] = manager + 0x90;
    cpu.x[1] = receiver;
    cpu.x[2] = cpu.sp + 0x10;
    cpu.x[3] = !stop;
    cpu.x[4] = 1;
    guest_call(&cpu, g_site.mp_actor_message);
    return true;
}

static bool near_remote_blast(const float pos[3], uint64_t now) {
    for (unsigned i = 0; i < sizeof remote_blasts / sizeof *remote_blasts; i++) {
        const RemoteBlast *blast = &remote_blasts[i];
        if (blast->at && now - blast->at < enemy_blast_ns &&
            distance_sq3(pos, blast->pos) <= enemy_blast_radius * enemy_blast_radius) return true;
    }
    return false;
}

static void set_enemy_health(TrackedEnemy *e, uint64_t actor, int32_t health) {
    if (health < 0) health = 0;
    ST32(actor + ENEMY_HEALTH_OFFSET, (uint32_t)health);
    e->health = health;
}

static void note_enemy_death(TrackedEnemy *e, bool share, bool own, uint64_t now) {
    unsigned index = 0;
    for (unsigned i = 1; i < ENEMY_DEATHS; i++)
        if (enemy_deaths[i].until < enemy_deaths[index].until) index = i;
    for (unsigned i = 0; i < ENEMY_TRACKED; i++)
        if (tracked_enemies[i].death == index + 1) tracked_enemies[i].death = 0;
    EnemyDeath *slot = &enemy_deaths[index];
    *slot = (EnemyDeath){.until = now + enemy_drop_ns, .share = share, .own = own, .family = e->family, .id = e->id};
    memcpy(slot->pos, e->pos, sizeof slot->pos);
    for (unsigned i = 0; i < ENEMY_WEAPONS; i++) slot->weapons[i] = e->weapons[i].ref;
    e->death = (uint8_t)(index + 1);
}

// ---- Enemy ranks (1.9.0). The level sensor turns the save's defeated-enemy counts into points: overall (+0x8),
// weapon (+0xc) and enemy (+0x10). An enemy placement ranks up by them as it loads (a red Bokoblin becomes a blue,
// black or silver one), so two saves load different enemies at the same spot. The host publishes its points and a
// client loads with them. Its own calculation (0x7001186bdc) runs again as areas load, just before placements rank
// up, so the hook right after it (mp_level_points, rt_mp_level_points) puts the host's points back, and every update
// does too. Enemies already loaded keep their rank until the area loads again. Leaving puts the client's own points
// back.
static const uint64_t level_sensor_owner = UINT64_C(0x7001e3b998);  // the instance that holds it at +0x1d0
// The host's points for the hook, which may run on a loading thread: the bits of three floats, and whether to use them.
static _Atomic uint32_t level_hook_bits[3];
static atomic_bool level_hook_on;

static struct {
    bool applied;      // the host's points are in this game's sensor
    float own[3];      // this game's points before they were
    float shown[3];    // the host's points last logged
} level_follow;

static void level_follow_reset(void) {
    memset(&level_follow, 0, sizeof level_follow);
    atomic_store(&level_hook_on, false);
}

static uint64_t level_sensor(void) {
    uint64_t heap_size = kernel_heap_size();
    if (strcmp(g_game_version, "1.9.0") || !guest_range(level_sensor_owner, 8)) return 0;
    uint64_t owner = LD64(level_sensor_owner);
    if (!heap_object(owner, heap_size, 0x1d8)) return 0;
    uint64_t sensor = LD64(owner + 0x1d0);
    return heap_object(sensor, heap_size, 0x28) ? sensor : 0;
}

static bool read_level(uint64_t sensor, float level[3]) {
    memcpy(level, (const void *)(uintptr_t)(sensor + 0x8), 3 * sizeof *level);
    for (unsigned i = 0; i < 3; i++)
        if (!(level[i] >= 0 && level[i] <= SWMP_LEVEL_POINTS_MAX)) return false;
    return true;
}

static void update_level(const SwmpM1Roster *roster) {
    uint64_t sensor = level_sensor();
    float level[3];
    if (roster->lobby_generation && roster->host) {
        bool valid = sensor && read_level(sensor, level);
        swmp_m1_publish_level(roster->lobby_generation, valid ? level : NULL);
        return;
    }
    bool follow = roster->lobby_generation && roster->level_valid && settings_multiplayer_sync_enemies();
    atomic_store(&level_hook_on, follow);
    if (follow) {
        for (unsigned i = 0; i < 3; i++) {
            uint32_t bits;
            memcpy(&bits, &roster->level[i], sizeof bits);
            atomic_store(&level_hook_bits[i], bits);
        }
    }
    if (!sensor) {
        level_follow.applied = false;
        return;
    }
    if (!follow) {
        if (level_follow.applied) {
            memcpy((void *)(uintptr_t)(sensor + 0x8), level_follow.own, sizeof level_follow.own);
            LOG("[multiplayer] enemy ranks follow this save again (points %.1f)\n", level_follow.own[0]);
        }
        level_follow.applied = false;
        return;
    }
    if (!level_follow.applied && read_level(sensor, level)) memcpy(level_follow.own, level, sizeof level);
    if (!level_follow.applied || memcmp(level_follow.shown, roster->level, sizeof level_follow.shown)) {
        LOG("[multiplayer] enemy ranks follow the host: points %.1f, weapon %.3f, enemy %.3f (this save %.1f)\n",
            roster->level[0], roster->level[1], roster->level[2], level_follow.own[0]);
        memcpy(level_follow.shown, roster->level, sizeof level_follow.shown);
    }
    memcpy((void *)(uintptr_t)(sensor + 0x8), roster->level, sizeof roster->level);
    level_follow.applied = true;
}

// Called right after the level sensor recalculates its points (mp_level_points).
void rt_mp_level_points(void) {
#ifdef SW_MULTIPLAYER
    if (!atomic_load(&level_hook_on)) return;
    uint64_t sensor = level_sensor();
    if (!sensor) return;
    for (unsigned i = 0; i < 3; i++) ST32(sensor + 0x8 + 4 * i, atomic_load(&level_hook_bits[i]));
#endif
}

// The enemies other peers own that this game can match: the host's table on a client, the clients' own tables on
// the host. Only an owner in this game's area counts. Lower owners come first, so a copy goes to the lowest.
static unsigned peer_enemy_entries(const SwmpM1Roster *roster, const SwmpPlayerSnapshot *local, uint64_t now_ms,
                                   SwmpEnemyState out[SWMP_MAX_PEERS * SWMP_ENEMY_SLOTS]) {
    unsigned count = 0;
    for (uint8_t owner = 0; owner < SWMP_MAX_PEERS; owner++) {
        const SwmpPosition *position = &roster->positions[owner];
        if (owner == roster->local_peer || !swmp_position_fresh(position, now_ms) ||
            position->snapshot.area_id != local->area_id) continue;
        const SwmpHostEnemies *t = roster->host ? &roster->client_enemies[owner] : &roster->enemies;
        if (!t->received_at || now_ms - t->received_at >= SWMP_POSITION_TIMEOUT_MS) continue;
        for (unsigned i = 0; i < t->table.count && count < SWMP_MAX_PEERS * SWMP_ENEMY_SLOTS; i++)
            if (t->table.enemies[i].owner == owner) out[count++] = t->table.enemies[i];
    }
    return count;
}

static const SwmpEnemyState *find_enemy_entry(const SwmpEnemyState *entries, unsigned count, uint8_t owner,
                                              uint16_t id, uint32_t family) {
    for (unsigned i = 0; i < count; i++)
        if (entries[i].owner == owner && entries[i].id == id && entries[i].family == family) return &entries[i];
    return NULL;
}

static void entry_position(const SwmpEnemyState *state, float pos[3]) {
    for (unsigned axis = 0; axis < 3; axis++) pos[axis] = state->position_mm[axis] / 1000.0f;
}

// A peer's spawn notice: the actor of an enemy its world spawned.
static void note_enemy_spawn(const SwmpEnemyHit *hit, uint64_t now) {
    if (hit->owner == enemy_local_peer || !enemy_spawnable(hit->action)) return;
    unsigned slot = ENEMY_SPAWN_NAMES;
    for (unsigned i = 0; i < ENEMY_SPAWN_NAMES && slot == ENEMY_SPAWN_NAMES; i++)
        if (enemy_spawns.names[i].at && enemy_spawns.names[i].owner == hit->owner &&
            enemy_spawns.names[i].id == hit->id && enemy_spawns.names[i].family == hit->family) slot = i;
    if (slot == ENEMY_SPAWN_NAMES) {
        slot = 0;
        for (unsigned i = 1; i < ENEMY_SPAWN_NAMES; i++)
            if (enemy_spawns.names[i].at < enemy_spawns.names[slot].at) slot = i;
        enemy_spawns.names[slot] = (EnemySpawnName){
            .owner = hit->owner, .id = hit->id, .family = hit->family, .first_at = now};
        snprintf(enemy_spawns.names[slot].name, sizeof enemy_spawns.names[slot].name, "%s", hit->action);
        LOG("[multiplayer] peer %u's world spawned enemy %u (%s)\n", hit->owner, hit->id, hit->action);
    }
    enemy_spawns.names[slot].at = now;
}

static void remove_enemy_spawn(Cpu *cpu, unsigned i, bool delete_copy) {
    uint64_t addr = enemy_spawns.storage + i * SLOT_SIZE;
    if (enemy_spawns.spawns[i].state == ENEMY_SPAWN_REQUESTED) {
        release_actor(cpu, addr, false);
    } else if (enemy_spawns.spawns[i].state == ENEMY_SPAWN_LIVE) {
        uint64_t actor = resolve(cpu, addr);
        // A dying copy finishes its death.
        if (actor && delete_copy && enemy_health(actor, kernel_heap_size()) > 0)
            call(cpu, g_site.mp_presence_delete, actor, 2, 0);
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
    }
    memset(&enemy_spawns.spawns[i], 0, sizeof enemy_spawns.spawns[i]);
}

static void remove_enemy_spawns(Cpu *cpu) {
    for (unsigned i = 0; enemy_spawns.storage && i < ENEMY_SPAWNS; i++)
        if (enemy_spawns.spawns[i].state != ENEMY_SPAWN_FREE) remove_enemy_spawn(cpu, i, true);
    memset(enemy_spawns.names, 0, sizeof enemy_spawns.names);
}

// Take each spawned copy once it is created, and mark it among the tracked enemies: it follows the owner's enemy and
// is never owned here.
static void poll_enemy_spawns(Cpu *cpu, uint64_t now) {
    for (unsigned i = 0; enemy_spawns.storage && i < ENEMY_SPAWNS; i++) {
        EnemySpawn *spawn = &enemy_spawns.spawns[i];
        uint64_t addr = enemy_spawns.storage + i * SLOT_SIZE;
        if (spawn->state == ENEMY_SPAWN_FREE) continue;
        if (spawn->state == ENEMY_SPAWN_REQUESTED) {
            if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
                bool kept = retain_actor(cpu, addr);
                call(cpu, g_site.mp_presence_release, addr, 0, 0);
                if (!kept) {
                    LOG("[multiplayer] copy of peer %u's enemy %u was not kept\n", spawn->owner, spawn->id);
                    memset(spawn, 0, sizeof *spawn);
                    continue;
                }
                spawn->state = ENEMY_SPAWN_LIVE;
                LOG("[multiplayer] copy of peer %u's enemy %u spawned here\n", spawn->owner, spawn->id);
            } else if (now >= spawn->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
                LOG("[multiplayer] copy of peer %u's enemy %u failed\n", spawn->owner, spawn->id);
                remove_enemy_spawn(cpu, i, false);
                continue;
            } else {
                continue;
            }
        }
        uint64_t actor = resolve(cpu, addr);
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        if (!actor) {
            call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
            memset(spawn, 0, sizeof *spawn);
            continue;
        }
        for (unsigned t = 0; t < ENEMY_TRACKED; t++) {
            TrackedEnemy *e = &tracked_enemies[t];
            if (!e->ref.unit || enemy_actors[t] != actor) continue;
            e->copy = true;
            e->id = spawn->id;
            e->authority = spawn->owner;
            e->unmatched_since = 0;
        }
    }
}

// Whether a copy may be one requested here that is not taken yet: it is not claimed meanwhile.
static bool near_pending_spawn(const TrackedEnemy *e) {
    for (unsigned i = 0; enemy_spawns.storage && i < ENEMY_SPAWNS; i++) {
        const EnemySpawn *spawn = &enemy_spawns.spawns[i];
        if (spawn->state == ENEMY_SPAWN_REQUESTED && spawn->family == e->family &&
            distance_sq3(spawn->pos, e->pos) <= enemy_spawn_pending_radius * enemy_spawn_pending_radius) return true;
    }
    return false;
}

// Spawn a copy of each peer's spawned enemy that has none here, and remove copies whose owner no longer lists them.
static void update_enemy_spawns(Cpu *cpu, const SwmpEnemyState *entries, unsigned count, const float origin[3],
                                uint64_t now) {
    for (unsigned i = 0; enemy_spawns.storage && i < ENEMY_SPAWNS; i++) {
        EnemySpawn *spawn = &enemy_spawns.spawns[i];
        if (spawn->state != ENEMY_SPAWN_LIVE) continue;
        if (find_enemy_entry(entries, count, spawn->owner, spawn->id, spawn->family)) {
            spawn->missing_since = 0;
        } else if (!spawn->missing_since) {
            spawn->missing_since = now;
        } else if (now - spawn->missing_since >= enemy_spawn_gone_ns) {
            LOG("[multiplayer] copy of peer %u's enemy %u removed: its owner no longer lists it\n", spawn->owner,
                spawn->id);
            remove_enemy_spawn(cpu, i, true);
        }
    }
    uint64_t context = spawn_context();
    if (!context || framepace_in_event()) return;
    for (unsigned n = 0; n < ENEMY_SPAWN_NAMES; n++) {
        EnemySpawnName *name = &enemy_spawns.names[n];
        if (!name->at) continue;
        if (now - name->at >= enemy_spawn_name_ns) {
            memset(name, 0, sizeof *name);
            continue;
        }
        if (now - name->first_at < enemy_spawn_wait_ns || name->tries >= ENEMY_SPAWN_TRIES ||
            (name->tried_at && now - name->tried_at < enemy_spawn_retry_ns)) continue;
        const SwmpEnemyState *entry = find_enemy_entry(entries, count, name->owner, name->id, name->family);
        if (!entry || (entry->flags & SWMP_ENEMY_DEAD)) continue;
        float pos[3];
        entry_position(entry, pos);
        if (distance_sq3(pos, origin) > enemy_spawn_radius * enemy_spawn_radius) continue;
        bool present = false;
        for (unsigned t = 0; t < ENEMY_TRACKED && !present; t++)
            present = tracked_enemies[t].ref.unit && tracked_enemies[t].id == entry->id &&
                tracked_enemies[t].authority == entry->owner;
        unsigned free_slot = ENEMY_SPAWNS;
        for (unsigned i = 0; i < ENEMY_SPAWNS && !present; i++) {
            const EnemySpawn *spawn = &enemy_spawns.spawns[i];
            if (spawn->state == ENEMY_SPAWN_FREE) {
                if (free_slot == ENEMY_SPAWNS) free_slot = i;
            } else if (spawn->owner == entry->owner && spawn->id == entry->id) {
                present = true;
            }
        }
        if (present || free_slot == ENEMY_SPAWNS) continue;
        if (!enemy_spawns.storage) enemy_spawns.storage = actor_slots_alloc();
        if (!enemy_spawns.storage) return;
        Pose pose = {.yaw = entry->yaw * (pi / 32768.0f)};
        memcpy(pose.position, pos, sizeof pose.position);
        uint64_t addr = enemy_spawns.storage + free_slot * SLOT_SIZE;
        bool requested = request_actor(cpu, addr, context, &pose, name->name, 0);
        name->tried_at = now;
        name->tries++;
        LOG("[multiplayer] spawning a copy of peer %u's enemy %u (%s) at %.1f, %.1f, %.1f%s\n", entry->owner,
            entry->id, name->name, pos[0], pos[1], pos[2], requested ? "" : " rejected");
        if (!requested) continue;
        memcpy(enemy_spawns.traveler_pos, pos, sizeof pos);
        enemy_spawns.traveler_until = now + enemy_traveler_ns;
        EnemySpawn *spawn = &enemy_spawns.spawns[free_slot];
        *spawn = (EnemySpawn){.state = ENEMY_SPAWN_REQUESTED, .owner = entry->owner, .id = entry->id,
                                      .family = entry->family, .deadline = now + request_ns};
        memcpy(spawn->pos, pos, sizeof spawn->pos);
    }
}

// ---- Enemy poses. A copy that fights this game's Link leads it: its place and bones go to the other games while a
// remote player is near enough to see it. A copy here that follows a leader holds its AI and shows that pose at the
// moment the leader's player is shown at, so a swing, a flinch, a fall and a death throw line up with that player's own
// moves. Its AI takes over again when Link attacks it, when it fights him, or when the poses stop.
enum { ENEMY_POSE_HISTORY = 8 };
static const float enemy_pose_radius = 60.0f, enemy_pose_melee_radius = 6.0f, enemy_pose_ranged_radius = 40.0f,
    enemy_pose_teleport = 6.0f;
// A copy that Link hurt within 2 s leads too: one he keeps hitting may never get to notice him.
static const uint64_t enemy_pose_attack_ns = UINT64_C(1200000000), enemy_pose_hurt_ns = UINT64_C(2000000000);
static SwmpEnemyPoseTable enemy_pose_tables[SWMP_MAX_PEERS][ENEMY_POSE_HISTORY];
static unsigned enemy_pose_count[SWMP_MAX_PEERS];
static SwmpEnemyPoseTable local_enemy_pose_table;  // the presence thread's (too large for its stack)
static uint64_t enemy_melee_at, enemy_ranged_at;
static bool enemy_poses_published;

RT_ON_RESET(multiplayer_enemy_poses_reset) {
    memset(enemy_pose_count, 0, sizeof enemy_pose_count);
    enemy_melee_at = enemy_ranged_at = 0;
    enemy_poses_published = false;
}

static uint32_t interpolate_rotation(uint32_t from, uint32_t to, float t);
static bool pose_root(const float *world, const float pos[3], int16_t out[3]);
static void pose_skeleton(const float (*own)[16], uint64_t bones, unsigned count, const float root[SWMP_POSE_ROOTS][3],
                          const uint32_t *const *rotation, float (*out)[16]);
static void matrix_rotation(const float *m, float q[4]);
static void rotation_matrix(const float q[4], float *m);

static void release_shadow(TrackedEnemy *e, const char *reason) {
    if (!e->shadow) return;
    unsigned body = HORSE_COPIES + e->shadow - 1u;
    hold_actor(body, 0);
    set_posed_body(body, 0, 0, 0, NULL);
    e->shadow = 0;
    LOG("[multiplayer] enemy %u plays its own pose again (%s)\n", e->id, reason);
}

static void release_shadows(void) {
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) release_shadow(&tracked_enemies[i], "enemy sync reset");
}

static bool sample_enemy_pose(const TrackedEnemy *e, uint64_t actor, uint64_t heap_size, SwmpEnemyPose *out) {
    RagdollRig rig = model_rig(actor, heap_size, SWMP_ENEMY_POSE_BONES);
    uint64_t world = rig.count > SWMP_POSE_ROOTS ? LD64(rig.skeleton + 0x20) : 0;
    if (!heap_object(world, heap_size, rig.count * 64)) return false;
    const float (*m)[16] = (const void *)(uintptr_t)world;
    float pos[3], q[4];
    actor_position(actor, pos);
    *out = (SwmpEnemyPose){.id = e->id, .owner = e->authority, .family = e->family, .bone_count = (uint8_t)rig.count};
    for (unsigned axis = 0; axis < 3; axis++) out->position_mm[axis] = (int32_t)lroundf(pos[axis] * 1000);
    const float *a = (const float *)(uintptr_t)(actor + 0x398);
    float r[16] = {a[0], a[4], a[8], 0, a[1], a[5], a[9], 0, a[2], a[6], a[10], 0};
    matrix_rotation(r, q);
    out->rotation = swmp_pack_rotation(q);
    for (unsigned i = 0; i < SWMP_POSE_ROOTS; i++)
        if (!pose_root(m[i], pos, out->root_mm[i])) return false;
    for (unsigned bone = 0; bone < rig.count; bone++) {
        matrix_rotation(m[bone], q);
        out->bones[bone] = swmp_pack_rotation(q);
    }
    return true;
}

static bool enemy_pose_table_fresh(const SwmpM1Roster *roster, uint8_t peer, uint32_t area, uint64_t now_ms) {
    const SwmpPeerEnemyPoses *t = &roster->enemy_poses[peer];
    return peer != roster->local_peer && roster->remotes.generation[peer] && t->received_at &&
        now_ms - t->received_at < SWMP_POSITION_TIMEOUT_MS && t->table.area_id == area;
}

static void queue_enemy_poses(const SwmpM1Roster *roster, uint32_t area, uint64_t now_ms) {
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        if (!enemy_pose_table_fresh(roster, peer, area, now_ms)) {
            enemy_pose_count[peer] = 0;
            continue;
        }
        SwmpEnemyPoseTable *list = enemy_pose_tables[peer];
        unsigned *count = &enemy_pose_count[peer];
        const SwmpEnemyPoseTable *t = &roster->enemy_poses[peer].table;
        if (*count && (int32_t)(t->sampled_ms - list[*count - 1].sampled_ms) <= 0) {
            if (t->sampled_ms == list[*count - 1].sampled_ms) continue;
            *count = 0;  // that peer's clock started again
        }
        if (*count == ENEMY_POSE_HISTORY) memmove(list, list + 1, --*count * sizeof *list);
        list[(*count)++] = *t;
    }
}

static const SwmpEnemyPose *table_enemy_pose(const SwmpEnemyPoseTable *t, const TrackedEnemy *e) {
    for (unsigned i = 0; i < t->count; i++) {
        const SwmpEnemyPose *p = &t->enemies[i];
        if (p->owner == e->authority && p->id == e->id && p->family == e->family) return p;
    }
    return NULL;
}

// The peer whose copy leads this one: the one it follows, or else the first that sends its pose. Zero for none.
static uint8_t enemy_pose_leader(const TrackedEnemy *e) {
    for (unsigned pass = 0; pass < 2; pass++)
        for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
            unsigned count = enemy_pose_count[peer];
            if ((!pass && (!e->follows || e->owner_peer != peer + 1)) || !count) continue;
            if (table_enemy_pose(&enemy_pose_tables[peer][count - 1], e)) return (uint8_t)(peer + 1);
        }
    return 0;
}

// The leader's pose at the moment that peer's remote Link is shown at (as horse_playback).
static bool enemy_pose_playback(uint8_t peer, const TrackedEnemy *e, uint64_t now_ms, SwmpEnemyPose *out) {
    const SwmpEnemyPoseTable *list = enemy_pose_tables[peer];
    unsigned count = enemy_pose_count[peer];
    // A leader that stopped sending it no longer fights that player.
    if (!count || !table_enemy_pose(&list[count - 1], e)) return false;
    const RemotePlayback *track = &playback[peer];
    float at = (float)(int32_t)(list[count - 1].sampled_ms - list[0].sampled_ms);
    if (track->count) {
        const PlaybackSample *s = track->samples;
        at = (float)(int32_t)(s[0].snapshot.sampled_ms - list[0].sampled_ms);
        if (track->count > 1 && now_ms > s[0].play_at)
            at += fminf(1, (float)(now_ms - s[0].play_at) / (float)(s[1].play_at - s[0].play_at)) *
                (float)(int32_t)(s[1].snapshot.sampled_ms - s[0].snapshot.sampled_ms);
    }
    unsigned first = 0;
    while (first + 1 < count && (float)(int32_t)(list[first + 1].sampled_ms - list[0].sampled_ms) <= at) first++;
    const SwmpEnemyPose *a = table_enemy_pose(&list[first], e);
    const SwmpEnemyPose *b = first + 1 < count ? table_enemy_pose(&list[first + 1], e) : NULL;
    if (!a) a = b;
    if (!a) return false;
    *out = *a;
    if (!b || a == b || a->bone_count != b->bone_count) return true;
    float start = (float)(int32_t)(list[first].sampled_ms - list[0].sampled_ms);
    float t = (at - start) / (float)(int32_t)(list[first + 1].sampled_ms - list[first].sampled_ms), distance_sq = 0;
    for (unsigned i = 0; i < 3; i++) {
        float d = (b->position_mm[i] - a->position_mm[i]) / 1000.0f;
        distance_sq += d * d;
    }
    if (!(t > 0) || distance_sq > enemy_pose_teleport * enemy_pose_teleport) return true;
    if (t > 1) t = 1;
    for (unsigned i = 0; i < 3; i++)
        out->position_mm[i] = (int32_t)lround(a->position_mm[i] + (double)t * (b->position_mm[i] - a->position_mm[i]));
    out->rotation = interpolate_rotation(a->rotation, b->rotation, t);
    for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++) {
        int16_t from = a->root_mm[i / 3][i % 3], to = b->root_mm[i / 3][i % 3];
        out->root_mm[i / 3][i % 3] = (int16_t)lroundf(from + t * (to - from));
    }
    for (unsigned bone = 0; bone < a->bone_count; bone++) out->bones[bone] = interpolate_rotation(a->bones[bone], b->bones[bone], t);
    return true;
}

static bool show_enemy_pose(Cpu *source, TrackedEnemy *e, uint64_t actor, const SwmpEnemyPose *p, uint64_t heap_size) {
    RagdollRig rig = model_rig(actor, heap_size, SWMP_ENEMY_POSE_BONES);
    uint64_t world = rig.count == p->bone_count ? LD64(rig.skeleton + 0x20) : 0, bones = world ? LD64(rig.resource + 0x18) : 0;
    if (!heap_object(world, heap_size, rig.count * 64) || !guest_range(bones, rig.count * 0x50)) return false;
    float q[4], m[16] = {0}, pos[3], matrix[12];
    for (unsigned i = 0; i < 3; i++) pos[i] = p->position_mm[i] / 1000.0f;
    swmp_unpack_rotation(p->rotation, q);
    rotation_matrix(q, m);
    Cpu cpu = *source;
    cpu.sp -= 0x40;
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) matrix[row * 4 + column] = m[column * 4 + row];
        matrix[row * 4 + 3] = pos[row];
    }
    memcpy((void *)(uintptr_t)(cpu.sp + 0x10), matrix, sizeof matrix);
    publish_matrix(&cpu, actor, true);
    memcpy(e->pos, pos, sizeof pos);

    static float posed[POSE_BONES][16];  // the presence thread's
    const uint32_t *rotation[POSE_BONES];
    float root[SWMP_POSE_ROOTS][3];
    for (unsigned bone = 0; bone < rig.count; bone++) rotation[bone] = &p->bones[bone];
    for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++) root[i / 3][i % 3] = pos[i % 3] + p->root_mm[i / 3][i % 3] / 1000.0f;
    pose_skeleton((const void *)(uintptr_t)world, bones, rig.count, root, rotation, posed);
    unsigned body = HORSE_COPIES + e->shadow - 1u;
    set_posed_body(body, rig.skeleton, rig.resource, rig.count, posed);
    // Its weapons hang on its hands.
    ItemRef held[ENEMY_WEAPONS];
    uint64_t parts[ENEMY_WEAPONS];
    unsigned part_count = 0;
    if (enemy_weapons(source, actor, heap_size, held))
        for (unsigned k = 0; k < ENEMY_WEAPONS; k++) {
            uint64_t weapon = held[k].unit ? item_actor(held[k], heap_size) : 0;
            if (weapon) parts[part_count++] = weapon;
        }
    set_posed_parts(body, parts, part_count, heap_size);
    return true;
}

static void update_enemy_poses(Cpu *cpu, const SwmpM1Roster *roster, const SwmpPlayerSnapshot *local, uint64_t now) {
    uint64_t heap_size = kernel_heap_size(), now_ms = now / UINT64_C(1000000);
    uint8_t me = roster->local_peer;
    bool posing = g_site.mp_ragdoll_palette && g_site.mp_actor_ai;
    queue_enemy_poses(roster, local->area_id, now_ms);
    // Link's own attack goes to his copy's AI, so it reacts at once.
    if (local->weapon_blur) enemy_melee_at = now;
    bool ranged = local_detonated_at && now - local_detonated_at < enemy_pose_attack_ns;
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) ranged |= local_items[i].arrow != SWMP_ARROW_NONE && !local_items[i].landed;
    if (ranged) enemy_ranged_at = now;
    float origin[3], remote[SWMP_MAX_PEERS][3];
    bool seen[SWMP_MAX_PEERS] = {0};
    for (unsigned axis = 0; axis < 3; axis++) origin[axis] = local->position_mm[axis] / 1000.0f;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const SwmpPosition *p = &roster->positions[peer];
        if (peer == me || !roster->remotes.generation[peer] || p->snapshot.area_id != local->area_id ||
            !swmp_position_fresh(p, now_ms)) continue;
        Pose at = snapshot_pose(&p->snapshot);
        memcpy(remote[peer], at.position, sizeof remote[peer]);
        seen[peer] = true;
    }

    SwmpEnemyPoseTable *table = &local_enemy_pose_table;
    *table = (SwmpEnemyPoseTable){.peer = me, .area_id = local->area_id, .sampled_ms = local->sampled_ms};
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        uint64_t actor = enemy_actors[i];
        if (!e->ref.unit || !actor) continue;
        bool alive = posing && e->id && e->health > 0 && !e->senses_only && !e->own_player_only;
        bool hurt = e->hurt_at && now - e->hurt_at < enemy_pose_hurt_ns;
        if (alive && (e->noticed_here || hurt) && !e->shadow && table->count < SWMP_ENEMY_POSE_SLOTS) {
            bool watched = false;
            for (uint8_t peer = 0; peer < SWMP_MAX_PEERS && !watched; peer++)
                watched = seen[peer] && distance_sq3(remote[peer], e->pos) < enemy_pose_radius * enemy_pose_radius;
            if (watched && sample_enemy_pose(e, actor, heap_size, &table->enemies[table->count])) table->count++;
        }
        float d = distance_sq3(e->pos, origin);
        bool attacked = (enemy_melee_at && now - enemy_melee_at < enemy_pose_attack_ns &&
                         d < enemy_pose_melee_radius * enemy_pose_melee_radius) ||
            (enemy_ranged_at && now - enemy_ranged_at < enemy_pose_attack_ns &&
             d < enemy_pose_ranged_radius * enemy_pose_ranged_radius);
        // Link's own fight with it comes first.
        uint8_t leader = alive && !e->noticed_here && !hurt ? enemy_pose_leader(e) : 0;
        bool want = leader && !attacked && !e->stasis_remote && !e->stasis_here && !enemy_stopped(actor);
        SwmpEnemyPose shown;
        const char *reason = !alive ? (e->health > 0 ? "unmatched" : "dead") : e->noticed_here || hurt ?
            "it fights this player" : attacked ? "Link attacks it" : !leader ? "no pose from a leader" : "Stasis";
        if (want && enemy_pose_playback((uint8_t)(leader - 1), e, now_ms, &shown)) {
            if (!e->shadow) {
                bool used[ENEMY_SHADOWS] = {0};
                for (unsigned k = 0; k < ENEMY_TRACKED; k++)
                    if (tracked_enemies[k].shadow) used[tracked_enemies[k].shadow - 1] = true;
                for (unsigned k = 0; k < ENEMY_SHADOWS && !e->shadow; k++)
                    if (!used[k]) e->shadow = (uint8_t)(k + 1);
                if (e->shadow) {
                    hold_actor(HORSE_COPIES + e->shadow - 1u, actor);
                    LOG("[multiplayer] enemy %u shows peer %u's pose\n", e->id, leader - 1);
                }
            }
            if (e->shadow && show_enemy_pose(cpu, e, actor, &shown, heap_size)) continue;
            reason = "its skeleton differs";
        }
        release_shadow(e, reason);
    }
    if (table->count || enemy_poses_published) swmp_m1_publish_enemy_poses(roster->lobby_generation, table);
    enemy_poses_published = table->count != 0;
}

static void update_enemies(Cpu *cpu, uint64_t player, const ItemRef equipped[SWMP_GEAR_SLOTS],
                           const SwmpM1Roster *roster, const SwmpPlayerSnapshot *local, uint64_t now, bool reset) {
    bool host = roster->host;
    bool enabled = roster->lobby_generation && player && local->area_id && settings_multiplayer_sync_enemies() &&
        !strcmp(g_game_version, "1.9.0");
    SwmpEnemyHit hits[SWMP_ENEMY_HIT_QUEUE];
    unsigned hit_count = swmp_m1_take_enemy_hits(roster->lobby_generation, hits);
    enemy_local_peer = roster->local_peer;
    // The kills and the Blood Moon count belong to the lobby, not to the area: a loading screen keeps them.
    uint64_t generation = settings_multiplayer_sync_enemies() ? roster->lobby_generation : 0;
    if (killed_generation != generation) {
        killed_generation = generation;
        clear_killed_placements();
        blood_moons_known = false;
    }
    if (reset || !enabled) {
        remove_enemy_spawns(cpu);
        clear_enemy_redirects();
        release_shadows();
        memset(enemy_pose_count, 0, sizeof enemy_pose_count);
        if (enemy_poses_published) swmp_m1_publish_enemy_poses(roster->lobby_generation, NULL);
        enemy_poses_published = false;
        memset(tracked_enemies, 0, sizeof tracked_enemies);
        memset(enemy_deaths, 0, sizeof enemy_deaths);
        if (enemies_published) swmp_m1_publish_enemies(roster->lobby_generation, NULL);
        enemies_published = false;
        if (!enabled) return;
    }
    if (framepace_paused()) return;
    uint64_t heap_size = kernel_heap_size(), now_ms = now / UINT64_C(1000000);

    bool open_world = local->area_id == GAME_PLACE_MAIN_FIELD_AREA;
    EnemyScan scan = {.cpu = cpu, .now = now, .heap_size = heap_size, .open_world = open_world,
                      .generation = roster->lobby_generation};
    memcpy(scan.keep, equipped, SWMP_GEAR_SLOTS * sizeof *equipped);
    scan.keep[SWMP_GEAR_SLOTS] = item_ref(LD64(player + 0x88), heap_size);
    for (unsigned axis = 0; axis < 3; axis++) scan.origin[axis] = local->position_mm[axis] / 1000.0f;
    for (unsigned i = 0; i < ENEMY_DEATHS; i++) scan.drops |= enemy_deaths[i].until > now && enemy_deaths[i].share;
    for (unsigned i = 0; i < PLACED_DROPS; i++) scan.placed |= now < placed_drops[i].until;
    if (scan.drops) {
        // A client must keep the peers' shared items it shows.
        for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++)
            for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) {
                const RemoteItem *item = &remote_items[peer][i];
                if (!item->retained || !item_storage[i]) continue;
                uint64_t addr = item_storage[i] + peer * SLOT_SIZE, actor = resolve(cpu, addr);
                if (actor) scan.remote[scan.remote_count++] = actor;
                call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            }
    }
    memset(enemy_actors, 0, sizeof enemy_actors);
    each_actor(player, heap_size, scan_enemy, &scan);
    for (unsigned i = 0; i < ENEMY_DEATHS; i++) enemy_deaths[i].captured = true;
    poll_enemy_spawns(cpu, now);

    const SwmpHostEnemies *table = &roster->enemies;
    bool table_recent = !host && table->received_at && now_ms - table->received_at < SWMP_POSITION_TIMEOUT_MS;
    if (host) {
        // The native midnight Blood Moon and the one the game starts itself when its memory runs low both play
        // Demo011_0.
        bool playing = framepace_in_event() && !strcmp(framepace_event_name(), "Demo011_0");
        if (playing && !blood_moon_playing) {
            blood_moons++;
            clear_killed_placements();
            LOG("[multiplayer] Blood Moon %u on the host\n", blood_moons);
        }
        blood_moon_playing = playing;
    } else if (table_recent) {
        // The Blood Moon timer follows the host's in any area, and the host's Blood Moon starts this game's.
        if (table->table.blood_moon_milli != SWMP_BLOOD_MOON_UNKNOWN && !framepace_in_event())
            world_blood_moon_follow(table->table.blood_moon_milli / 1000.0f);
        // A game outside the open world has its Blood Moon once it is back.
        uint8_t count = table->table.blood_moons;
        bool behind = blood_moons_known && count != blood_moons;
        if (!behind || blood_moon_request()) {
            if (behind) LOG("[multiplayer] the host's Blood Moon %u starts this game's\n", count);
            if (behind) clear_killed_placements();
            blood_moons = count;
            blood_moons_known = true;
        }
    }
    if (host) {
        for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) take_killed_placements(&roster->client_enemies[peer], now_ms);
    } else if (blood_moons_known) {
        take_killed_placements(table, now_ms);
    }

    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        if (!e->ref.unit) continue;
        uint64_t actor = enemy_actors[i];
        if (!actor) {
            release_shadow(e, "unloaded");
            if (now - e->seen_at >= enemy_lost_ns) *e = (TrackedEnemy){0};
            continue;
        }
        // A dying body can be thrown some way. Its drops appear where it vanishes.
        // A far one dies only once its actor runs again.
        if (e->death) {
            memcpy(enemy_deaths[e->death - 1].pos, e->pos, sizeof e->pos);
            enemy_deaths[e->death - 1].until = now + enemy_drop_ns;
        }
        int32_t health = enemy_health(actor, heap_size);
        if (health < e->health) {
            // Damage in this game: Link's attack, his bomb, fire or a fall. A peer's blast is its owner's to report.
            uint32_t damage = (uint32_t)(e->health - health);
            e->health = health;
            e->hurt_at = now;
            if (near_remote_blast(e->pos, now)) {
                if (enemy_owned(e)) {
                    if (now - e->blast_at >= enemy_blast_ns) e->blast_damage = 0;
                    e->blast_damage += damage;
                    e->blast_at = now;
                }
            } else if (e->id) {
                if (!e->senses_only) e->sensed_at = now;
                e->hit_damage += damage;
                if (!e->hit_at) e->hit_at = now;
            }
        } else if (health > e->health) {
            e->health = health;
        }
        update_enemy_weapons(cpu, e, actor, equipped, scan.origin, roster->lobby_generation, heap_size, now);
        bool stopped = enemy_stopped(actor);
        if (e->stasis_remote) {
            // A peer's Stasis holds this copy until that peer's copy is released. The enemy keeps the native
            // countdown itself, so this copy usually comes out at the same time as the caster's.
            if (!stopped && now - e->stasis_remote_at >= enemy_stasis_grace_ns) {
                e->stasis_remote = false;
                e->stasis_remote_at = now;
                LOG("[multiplayer] enemy %u came out of a peer's Stasis\n", e->id);
            } else if (stopped && now - e->stasis_remote_at >= enemy_stasis_limit_ns) {
                send_enemy_stasis(cpu, actor, false);
                e->stasis_remote = false;
                e->stasis_remote_at = now;
                LOG("[multiplayer] enemy %u released after a peer's Stasis timed out\n", e->id);
            }
        } else if (stopped != e->stasis_here && e->id && !framepace_in_event() &&
                   (!e->stasis_remote_at || now - e->stasis_remote_at >= enemy_stasis_grace_ns)) {
            // This player's Stasis stopped or released the copy here.
            e->stasis_here = stopped;
            SwmpEnemyHit hit = {.family = e->family, .id = e->id, .owner = e->authority,
                                .reaction = stopped ? SWMP_ENEMY_REACTION_STASIS : SWMP_ENEMY_REACTION_RELEASE};
            if (e->id && swmp_m1_send_enemy_hit(roster->lobby_generation, &hit))
                LOG("[multiplayer] enemy %u %s by Stasis here\n", e->id, stopped ? "stopped" : "released");
        }
        if (e->hit_at) {
            // Send the hit once the reaction it played is known. Damage from this player's own blast waits a moment
            // longer: the owner's copy of the blast arrives with the bomb's pose, and the owner counts its damage
            // there against this report.
            uint64_t controller = animation_controller(actor, heap_size);
            const char *state = controller ? animation_state(cpu, controller, 0, 0) : "";
            if (!e->hit_reaction)
                e->hit_reaction = !strcmp(state, "BlownOff") ? SWMP_ENEMY_REACTION_BLOWN :
                    !strcmp(state, "SmallDamage") ? SWMP_ENEMY_REACTION_SMALL : SWMP_ENEMY_REACTION_NONE;
            uint8_t reaction = e->hit_reaction;
            bool own_blast = local_detonated_at && now - local_detonated_at < enemy_blast_ns;
            if ((reaction || now - e->hit_at >= enemy_reaction_ns) &&
                (!own_blast || now - e->hit_at >= enemy_own_blast_ns)) {
                if (!reaction && e->health > 0) reaction = SWMP_ENEMY_REACTION_SMALL;
                SwmpEnemyHit hit = {.family = e->family, .id = e->id, .owner = e->authority, .reaction = reaction,
                                    .damage = (uint16_t)(e->hit_damage > UINT16_MAX ? UINT16_MAX : e->hit_damage)};
                if (e->id && hit.damage && swmp_m1_send_enemy_hit(roster->lobby_generation, &hit))
                    LOG("[multiplayer] enemy %u hit here for %u (reaction %u, health %d)\n", e->id, hit.damage,
                        reaction, e->health);
                e->hit_at = 0;
                e->hit_damage = 0;
                e->hit_reaction = SWMP_ENEMY_REACTION_NONE;
            }
        }
        if (e->health <= 0 && !e->died_at) {
            e->died_at = now;
            if (open_world && !e->revives) note_killed_placement(e->placement);
            note_enemy_death(e, e->id != 0, enemy_owned(e), now);
            LOG("[multiplayer] enemy %u died here\n", e->id);
        }
    }

    // Another peer's hit, notice, Stasis or spawn.
    for (unsigned k = 0; k < hit_count; k++) {
        uint8_t reaction = hits[k].reaction;
        if (reaction == SWMP_ENEMY_REACTION_SPAWN) {
            note_enemy_spawn(&hits[k], now);
            continue;
        }
        if (reaction == SWMP_ENEMY_REACTION_PLACED) {
            note_placed_drop(&hits[k], now);
            continue;
        }
        uint64_t actor;
        TrackedEnemy *e = enemy_by_id(hits[k].owner, hits[k].id, hits[k].family, &actor);
        if (!e || e->health <= 0) continue;
        if (reaction == SWMP_ENEMY_REACTION_NOTICE) {
            // A Molduga follows the lowest peer whose copy hunts its own player: another peer's report replaces
            // the leader's only once the leader's are old.
            if (hits[k].attacker < SWMP_MAX_PEERS && e->senses_only && e->owner_peer &&
                hits[k].attacker + 1 > e->owner_peer && now - e->owner_at < enemy_follow_stale_ns) {
                e->engaged_until[hits[k].attacker] = now + enemy_notice_hold_ns;
                continue;
            }
            if (hits[k].attacker < SWMP_MAX_PEERS) {
                e->noticed_until = e->engaged_until[hits[k].attacker] = now + enemy_notice_hold_ns;
                // The leader's speed between its last two notices.
                float dt = e->owner_peer == hits[k].attacker + 1 && e->owner_at ? (now - e->owner_at) / 1e9f : 0;
                float speed = 0;
                for (unsigned axis = 0; axis < 3; axis++) {
                    float pos = hits[k].position_mm[axis] / 1000.0f;
                    e->owner_velocity[axis] = dt > 0.05f && dt < 1.5f ? (pos - e->owner_pos[axis]) / dt : 0;
                    speed += e->owner_velocity[axis] * e->owner_velocity[axis];
                    e->owner_pos[axis] = pos;
                }
                if (speed > enemy_follow_top_speed * enemy_follow_top_speed)
                    memset(e->owner_velocity, 0, sizeof e->owner_velocity);
                e->owner_at = now;
                e->noticed_by = e->owner_peer = (uint8_t)(hits[k].attacker + 1);
            }
            continue;
        }
        if (reaction == SWMP_ENEMY_REACTION_ACTION) {
            // The leader's attack, on a copy that follows it. update_enemy_targets plays it.
            if (hits[k].attacker + 1 != e->owner_peer) continue;
            snprintf(e->replay, sizeof e->replay, "%s", hits[k].action);
            e->replay_at = now;
            continue;
        }
        if (reaction == SWMP_ENEMY_REACTION_DISARM || reaction == SWMP_ENEMY_REACTION_TAKEN) {
            apply_enemy_weapon(cpu, e, actor, &hits[k], heap_size);
            continue;
        }
        if (reaction == SWMP_ENEMY_REACTION_STASIS || reaction == SWMP_ENEMY_REACTION_RELEASE) {
            bool stop = reaction == SWMP_ENEMY_REACTION_STASIS;
            // A copy this player stopped stays with this player's Stasis.
            if (e->stasis_here || (stop && enemy_stopped(actor)) || (!stop && !e->stasis_remote)) continue;
            if (send_enemy_stasis(cpu, actor, stop)) {
                e->stasis_remote = stop;
                e->stasis_remote_at = now;
                LOG("[multiplayer] enemy %u %s by peer %u's Stasis\n", e->id, stop ? "stopped" : "released",
                    hits[k].attacker);
            }
            continue;
        }
        uint32_t damage = hits[k].damage;
        bool owned = enemy_owned(e);
        if (owned && e->blast_damage && now - e->blast_at < enemy_blast_ns) {
            // A peer's blast took health from the copy here too. Count it once.
            uint32_t absorbed = damage < e->blast_damage ? damage : e->blast_damage;
            e->blast_damage -= absorbed;
            damage -= absorbed;
        }
        if (owned) set_enemy_health(e, actor, e->health - (int32_t)damage);
        if (e->health > 0 && !enemy_stopped(actor) && !e->shadow) play_enemy_reaction(cpu, actor, reaction);
        LOG("[multiplayer] enemy %u hit by peer %u for %u (health %d)\n", e->id, hits[k].attacker, hits[k].damage,
            e->health);
    }
    update_enemy_targets(cpu, player, scan.origin, roster, now);
    update_enemy_poses(cpu, roster, local, now);

    // Copies of the enemies other peers own. A match the owner no longer lists is dropped, so the copy can be matched
    // again or owned here.
    SwmpEnemyState entries[SWMP_MAX_PEERS * SWMP_ENEMY_SLOTS];
    unsigned entry_count = peer_enemy_entries(roster, local, now_ms, entries);
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        if (!e->ref.unit || !e->id || enemy_owned(e) ||
            find_enemy_entry(entries, entry_count, e->authority, e->id, e->family)) continue;
        e->id = 0;
        e->unmatched_since = now;
    }
    for (unsigned j = 0; j < entry_count; j++) {
        const SwmpEnemyState *state = &entries[j];
        TrackedEnemy *match = NULL;
        unsigned match_index = 0;
        float best = enemy_match_radius * enemy_match_radius;
        bool taken = false;
        float pos[3];
        entry_position(state, pos);
        for (unsigned i = 0; i < ENEMY_TRACKED && !taken; i++) {
            TrackedEnemy *e = &tracked_enemies[i];
            if (!e->ref.unit || !enemy_actors[i]) continue;
            if (e->id == state->id && e->authority == state->owner) {
                taken = true;
                match = e;
                match_index = i;
                break;
            }
            // Only a lower peer's enemy is followed: a higher peer hands its own over to this one's. A copy spawned
            // for a peer's spawned enemy follows that peer whoever it is, and is already matched.
            bool free_copy = state->owner < roster->local_peer && (!e->id || enemy_owned(e));
            // A placed enemy is its map placement in every world, wherever it has wandered. Only spawned ones (no
            // placement) go by family and position.
            if (!free_copy || e->family != state->family || e->placement != state->placement ||
                e->health <= 0 || (state->flags & SWMP_ENEMY_DEAD)) continue;
            float d = distance_sq3(e->pos, pos);
            if (state->placement) {
                best = d, match = e, match_index = i;
                break;
            }
            if (d <= best) best = d, match = e, match_index = i;
        }
        if (!match) continue;
        if (!taken) {
            if (enemy_owned(match)) {
                // The lower peer runs it now. The health it lost here goes with it.
                LOG("[multiplayer] enemy %u handed over to peer %u's enemy %u (%.1f m apart)\n", match->id,
                    state->owner, state->id, sqrtf(best));
                if (match->health > 0 && match->health < state->health) {
                    SwmpEnemyHit hit = {.family = state->family, .id = state->id, .owner = state->owner,
                                        .damage = (uint16_t)(state->health - match->health),
                                        .reaction = SWMP_ENEMY_REACTION_NONE};
                    swmp_m1_send_enemy_hit(roster->lobby_generation, &hit);
                }
            } else {
                LOG("[multiplayer] enemy %u of peer %u matched (%.1f m apart)\n", state->id, state->owner,
                    sqrtf(best));
            }
            match->id = state->id;
            match->authority = state->owner;
            match->unmatched_since = 0;
        }
        uint64_t actor = enemy_actors[match_index];
        if (match->senses_only && match->health > 0 && !(state->flags & SWMP_ENEMY_DEAD))
            follow_idle_enemy(cpu, match, actor, pos, now);
        int32_t health = state->flags & SWMP_ENEMY_DEAD ? 0 : state->health;
        // A hit here may not have reached the owner yet. Never raise the health.
        if (health < match->health && match->health > 0) {
            set_enemy_health(match, actor, health);
            if (health <= 0) {
                match->died_at = now;
                if (open_world && !match->revives) note_killed_placement(match->placement);
                note_enemy_death(match, true, false, now);
                LOG("[multiplayer] enemy %u died on peer %u\n", match->id, state->owner);
            }
        }
    }
    // A copy no lower peer lists is owned here: at once on the host, and after a moment on a client, whose table
    // from the host may not list it yet. A higher peer that owns it too hands it over once it sees this one's.
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        if (!e->ref.unit || !enemy_actors[i] || e->copy || e->health <= 0) continue;
        if (open_world && placement_killed(e->placement) && (!e->id || enemy_owned(e)) && !framepace_in_event()) {
            // It died in another game while this one was away. Its drops were shared there, so this copy's go, and so
            // do its weapons, which may still be loading.
            if (!e->unmatched_since) e->unmatched_since = now;
            if (now - e->unmatched_since < enemy_away_ns) continue;
            LOG("[multiplayer] enemy %u (placement %08x) died while this game was away, killed here\n", e->id,
                e->placement);
            set_enemy_health(e, enemy_actors[i], 0);
            e->id = 0;
            e->died_at = now;
            note_enemy_death(e, true, false, now);
            continue;
        }
        if (e->id) continue;
        if (!e->unmatched_since) e->unmatched_since = now;
        if ((!host && now - e->unmatched_since < enemy_claim_ns) || near_pending_spawn(e)) continue;
        if (!++next_enemy_id) ++next_enemy_id;
        e->id = next_enemy_id;
        e->authority = roster->local_peer;
        e->unmatched_since = 0;
        if (!host) LOG("[multiplayer] enemy %u owned here\n", e->id);
    }
    update_enemy_spawns(cpu, entries, entry_count, scan.origin, now);

    // The enemies owned here, nearest first, with a dead one for a few seconds so every copy dies. The host's table
    // also carries its Blood Moons.
    SwmpEnemyTable out = {.area_id = local->area_id, .blood_moon_milli = SWMP_BLOOD_MOON_UNKNOWN};
    if (host || blood_moons_known) {
        out.blood_moons = blood_moons;
        publish_killed_placements(&out, now);
    }
    if (host) {
        float blood_moon;
        if (world_blood_moon_read(&blood_moon)) out.blood_moon_milli = (uint32_t)lroundf(blood_moon * 1000);
    }
    float distance[SWMP_ENEMY_SLOTS];
    for (unsigned i = 0; i < ENEMY_TRACKED; i++) {
        TrackedEnemy *e = &tracked_enemies[i];
        if (!e->ref.unit || !enemy_actors[i] || !enemy_owned(e) || (e->died_at && now - e->died_at >= enemy_dead_ns))
            continue;
        // A spawned enemy's actor goes to the other peers, which spawn a copy of it.
        if (e->spawn_name[0] && e->health > 0 && (!e->spawn_sent_at || now - e->spawn_sent_at >= enemy_spawn_notice_ns)) {
            SwmpEnemyHit hit = {.family = e->family, .id = e->id, .owner = e->authority,
                                .reaction = SWMP_ENEMY_REACTION_SPAWN};
            for (unsigned axis = 0; axis < 3; axis++) hit.position_mm[axis] = (int32_t)lroundf(e->pos[axis] * 1000);
            snprintf(hit.action, sizeof hit.action, "%s", e->spawn_name);
            if (swmp_m1_send_enemy_hit(roster->lobby_generation, &hit)) {
                if (!e->spawn_sent_at) LOG("[multiplayer] enemy %u was spawned here (%s)\n", e->id, e->spawn_name);
                e->spawn_sent_at = now;
            }
        }
        float d = distance_sq3(e->pos, scan.origin);
        unsigned at = out.count;
        if (out.count == SWMP_ENEMY_SLOTS) {
            at = 0;
            for (unsigned j = 1; j < SWMP_ENEMY_SLOTS; j++) if (distance[j] > distance[at]) at = j;
            if (distance[at] <= d) continue;
        } else {
            out.count++;
        }
        distance[at] = d;
        SwmpEnemyState *state = &out.enemies[at];
        *state = (SwmpEnemyState){.id = e->id, .owner = e->authority, .family = e->family,
                                  .placement = e->placement, .yaw = e->yaw,
                                  .health = (uint16_t)(e->health > 0 ? e->health : 0),
                                  .flags = e->health <= 0 ? SWMP_ENEMY_DEAD : 0};
        for (unsigned axis = 0; axis < 3; axis++) state->position_mm[axis] = (int32_t)lroundf(e->pos[axis] * 1000);
    }
    // Nearest first: the host keeps its nearest when it makes room for its clients' enemies.
    for (unsigned i = 1; i < out.count; i++)
        for (unsigned j = i; j > 0 && distance[j] < distance[j - 1]; j--) {
            SwmpEnemyState state = out.enemies[j];
            out.enemies[j] = out.enemies[j - 1];
            out.enemies[j - 1] = state;
            float d = distance[j];
            distance[j] = distance[j - 1];
            distance[j - 1] = d;
        }
    swmp_m1_publish_enemies(roster->lobby_generation, &out);
    enemies_published = true;
}


// ---- Horses (1.9.0). Every horse near the players is one horse: the game of its rider, or else the one that had it
// first, runs it and publishes its place and its pose. The other games show the same native horse (their own one, or a
// copy they make with its mane, saddle and reins), hold its AI and put it where the running game has it. Link can get
// on any of them, and then his game runs it. A horse another player registered stays theirs: this game forgets it as
// the last ridden horse, so it can't be registered here, and the whistle only ever calls Link's own.
enum { HORSE_HISTORY = 8, HORSE_GEAR = 48, HORSE_LIFE = 0xb80, HORSE_UNIT = 0xb10, HORSE_OWN_LINK = 0x20, HORSE_LAST_LINK = 0x30,
       HORSE_LARGE_LINK = 0x40, HORSE_ROYAL_LINK = 0x50,
       HORSE_MAX_LIFE_SLOT = 0xf0, HORSE_BOND_SLOT = 0xe8 };
static const float horse_scan_radius = 150.0f, horse_show_radius = 60.0f, horse_keep_radius = 80.0f,
    horse_wild_radius = 60.0f, horse_near_radius = 60.0f, horse_teleport = 6.0f,
    horse_take_radius = 25.0f, horse_away_radius = 35.0f, horse_gear_radius = 3.0f;
// A wild horse that appears here waits this long for a peer that already has the herd, the lowest peer the least. A
// horse whose game stopped sending it (its player left the area) is taken over after horse_lost_ns by the same order.
static const uint64_t horse_claim_ns = UINT64_C(1000000000), horse_lost_ns = UINT64_C(1500000000),
    horse_order_ns = UINT64_C(700000000), horse_removed_ns = UINT64_C(3000000000), horse_attack_ns = UINT64_C(1500000000),
    horse_dismount_ns = UINT64_C(600000000), horse_warped_ns = UINT64_C(1500000000);

typedef struct {
    bool used, keyed, held, copy, removed;
    ItemRef ref;
    SwmpHorseState state;       // what this game publishes, or the running game's latest
    uint8_t runner;             // the peer whose game runs it
    uint64_t found_at, seen_at, entry_at, removed_at, warped_at;
    uint8_t played, warps;      // the animation state and warp effect shown here
    bool warping, closed;       // closed: a peer rides it or it is dead, so Link can't get on (the attentions in open_mask are off)
    uint32_t open_mask;
    int32_t life;               // the life this game last set or saw
    float pos[3];
} SyncedHorse;

typedef struct {
    bool requested, live;
    uint16_t id;
    uint8_t origin;
    uint64_t deadline;
} HorseCopy;

static SyncedHorse synced_horses[HORSE_COPIES];
static HorseCopy horse_copies[SWMP_MAX_PEERS];
static uint64_t horse_storage, horse_attacked_at, horse_rider_until;
static SwmpHorseTable horse_tables[SWMP_MAX_PEERS][HORSE_HISTORY];
static unsigned horse_table_count[SWMP_MAX_PEERS];
static uint16_t next_horse_id;
static uint8_t own_horse_claim;

static void hold_horse(SyncedHorse *h, uint64_t actor, bool hold) {
    unsigned i = (unsigned)(h - synced_horses);
    hold_actor(i, hold ? actor : 0);
    h->held = hold;
    if (!hold) set_posed_body(i, 0, 0, 0, NULL);
}

static void forget_horse(SyncedHorse *h) {
    hold_horse(h, 0, false);
    memset(h, 0, sizeof *h);
}

RT_ON_RESET(multiplayer_horses_reset) {
    memset(synced_horses, 0, sizeof synced_horses);
    memset(horse_copies, 0, sizeof horse_copies);
    memset(horse_table_count, 0, sizeof horse_table_count);
    horse_storage = horse_keys = horse_attacked_at = horse_rider_until = 0;
}

static bool horse_name(const char *name) {
    return name && !strncmp(name, "GameRomHorse", 12) && strncmp(name + 12, "Saddle", 6) && strncmp(name + 12, "Reins", 5);
}

// The horse Link is on, getting on, or getting off.
static uint64_t ridden_horse(uint64_t player, uint64_t heap_size) {
    uint64_t horse = heap_object(player, heap_size, 0x88) ? LD64(player + 0x80) : 0;
    return heap_object(horse, heap_size, 0xc18) && horse_name(actor_name(horse, heap_size)) ? horse : 0;
}

static void matrix_rotation(const float *m, float q[4]) {
    // Column-major 4x4. Bones can carry a scale, so use the unit axes.
    float a[3][3];
    for (unsigned column = 0; column < 3; column++) {
        const float *v = m + column * 4;
        float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        for (unsigned row = 0; row < 3; row++) a[row][column] = length > 1e-6f ? v[row] / length : row == column;
    }
    float trace = a[0][0] + a[1][1] + a[2][2];
    if (trace > 0) {
        float s = 2 * sqrtf(trace + 1);
        q[3] = s / 4, q[0] = (a[2][1] - a[1][2]) / s, q[1] = (a[0][2] - a[2][0]) / s, q[2] = (a[1][0] - a[0][1]) / s;
        return;
    }
    unsigned i = a[1][1] > a[0][0] ? 1 : 0;
    if (a[2][2] > a[i][i]) i = 2;
    unsigned j = (i + 1) % 3, k = (i + 2) % 3;
    float s = 2 * sqrtf(fmaxf(1e-9f, 1 + a[i][i] - a[j][j] - a[k][k]));
    q[i] = s / 4, q[3] = (a[k][j] - a[j][k]) / s, q[j] = (a[j][i] + a[i][j]) / s, q[k] = (a[k][i] + a[i][k]) / s;
}

static void rotation_matrix(const float q[4], float *m) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    const float a[9] = {
        1 - 2 * (y*y + z*z), 2 * (x*y + z*w), 2 * (x*z - y*w),
        2 * (x*y - z*w), 1 - 2 * (x*x + z*z), 2 * (y*z + x*w),
        2 * (x*z + y*w), 2 * (y*z - x*w), 1 - 2 * (x*x + y*y),
    };
    for (unsigned i = 0; i < 9; i++) m[i / 3 * 4 + i % 3] = a[i];
}

static uint32_t interpolate_rotation(uint32_t from, uint32_t to, float t) {
    float a[4], b[4], dot = 0, length = 0;
    swmp_unpack_rotation(from, a);
    swmp_unpack_rotation(to, b);
    for (unsigned i = 0; i < 4; i++) dot += a[i] * b[i];
    for (unsigned i = 0; i < 4; i++) {
        a[i] += t * ((dot < 0 ? -b[i] : b[i]) - a[i]);
        length += a[i] * a[i];
    }
    length = sqrtf(length);
    for (unsigned i = 0; i < 4; i++) a[i] /= length;
    return swmp_pack_rotation(a);
}

static void interpolate_rider(const SwmpRiderPose *a, const SwmpRiderPose *b, float t, SwmpRiderPose *out) {
    if (memcmp(a->mask, b->mask, sizeof a->mask)) return;
    for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++) {
        int16_t from = a->root_mm[i / 3][i % 3], to = b->root_mm[i / 3][i % 3];
        out->root_mm[i / 3][i % 3] = (int16_t)lroundf(from + t * (to - from));
    }
    for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++)
        if (swmp_rider_bone(a, bone)) out->rotation[bone] = interpolate_rotation(a->rotation[bone], b->rotation[bone], t);
}

static bool pose_root(const float *world, const float pos[3], int16_t out[3]) {
    for (unsigned axis = 0; axis < 3; axis++) {
        float mm = (world[12 + axis] - pos[axis]) * 1000;
        if (!(fabsf(mm) <= INT16_MAX)) return false;
        out[axis] = (int16_t)lroundf(mm);
    }
    return true;
}

// The face and the fingers keep the remote Link's own clip.
static bool rider_bone_sent(const char *name) {
    static const char *const left[] = {"Finger", "Thumb", "Index", "Middle", "Ring", "Pinky", "Eye", "Lip", "Cheek", "Chin",
        "Nose", "Teeth", "Tooth", "Tongue", "Mouth", "Ear", "Brow", "Face", "Jaw", "Hair"};
    for (unsigned i = 0; i < sizeof left / sizeof *left; i++)
        if (strstr(name, left[i])) return false;
    return true;
}

// Link on a horse plays blends of several clips at once (the gait, leaning into a turn, a swing, aiming). His posed
// skeleton has all of them, and it follows the horse's back on a slope and in a jump.
static void sample_rider(uint64_t actor, uint64_t heap_size, uint64_t now, SwmpPlayerSnapshot *sample) {
    static uint64_t mask_resource;
    static uint8_t mask[SWMP_RIDER_MASK_SIZE];
    if (!g_site.mp_ragdoll_palette || !g_site.mp_actor_ai || sample->ragdoll) return;
    if (ridden_horse(actor, heap_size)) horse_rider_until = now + horse_dismount_ns;
    else if (now >= horse_rider_until) return;
    RagdollRig rig = ragdoll_rig(actor, heap_size);
    if (rig.count != SWMP_RAGDOLL_BONES) return;
    uint64_t world = LD64(rig.skeleton + 0x20), bones = LD64(rig.resource + 0x18);
    if (!heap_object(world, heap_size, rig.count * 64) || !guest_range(bones, rig.count * 0x50)) return;
    if (mask_resource != rig.resource) {
        memset(mask, 0, sizeof mask);
        for (unsigned bone = 0; bone < rig.count; bone++)
            if (bone < SWMP_POSE_ROOTS || rider_bone_sent(ragdoll_bone_name(bones, bone))) mask[bone / 8] |= 1u << (bone % 8);
        mask_resource = rig.resource;
    }
    const float (*m)[16] = (const void *)(uintptr_t)world;
    float pos[3];
    for (unsigned i = 0; i < 3; i++) pos[i] = sample->position_mm[i] / 1000.0f;
    for (unsigned i = 0; i < SWMP_POSE_ROOTS; i++)
        if (!pose_root(m[i], pos, sample->rider.root_mm[i])) return;
    memcpy(sample->rider.mask, mask, sizeof mask);
    for (unsigned bone = 0; bone < rig.count; bone++) {
        if (!swmp_rider_bone(&sample->rider, bone)) continue;
        float q[4];
        matrix_rotation(m[bone], q);
        sample->rider.rotation[bone] = swmp_pack_rotation(q);
    }
    sample->ragdoll = SWMP_POSE_RIDER;
}

// Pose a copy of a skeleton from sent rotations. Its own latest pose gives each bone's offset from its parent, and the
// whole local transform of a bone that wasn't sent (a null rotation).
static void pose_skeleton(const float (*own)[16], uint64_t bones, unsigned count, const float root[SWMP_POSE_ROOTS][3],
                          const uint32_t *const *rotation, float (*out)[16]) {
    for (unsigned bone = 0; bone < count; bone++) {
        unsigned parent = LD16(bones + bone * 0x50 + 0x1a);
        memcpy(out[bone], own[bone], sizeof out[bone]);
        if (bone >= SWMP_POSE_ROOTS && parent < bone) {
            float inverse[16], local[16];
            if (affine_inverse(inverse, own[parent])) {
                affine_multiply(local, inverse, own[bone]);
                affine_multiply(out[bone], out[parent], local);
            }
        }
        if (rotation[bone]) {
            float q[4];
            swmp_unpack_rotation(*rotation[bone], q);
            rotation_matrix(q, out[bone]);
            out[bone][3] = out[bone][7] = out[bone][11] = 0;
            out[bone][15] = 1;
        }
        if (bone < SWMP_POSE_ROOTS) memcpy(out[bone] + 12, root[bone], 3 * sizeof(float));
    }
}

static bool update_rider(uint64_t actor, const Pose *pose, const SwmpPlayerSnapshot *sample, float (*out)[16]) {
    uint64_t heap_size = kernel_heap_size();
    RagdollRig rig = ragdoll_rig(actor, heap_size);
    uint64_t world = rig.count == SWMP_RAGDOLL_BONES ? LD64(rig.skeleton + 0x20) : 0;
    uint64_t bones = world ? LD64(rig.resource + 0x18) : 0;
    if (!heap_object(world, heap_size, rig.count * 64) || !guest_range(bones, rig.count * 0x50)) return false;
    const uint32_t *rotation[SWMP_RAGDOLL_BONES];
    float root[SWMP_POSE_ROOTS][3];
    for (unsigned bone = 0; bone < SWMP_RAGDOLL_BONES; bone++)
        rotation[bone] = swmp_rider_bone(&sample->rider, bone) ? &sample->rider.rotation[bone] : NULL;
    for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++)
        root[i / 3][i % 3] = pose->position[i % 3] + sample->rider.root_mm[i / 3][i % 3] / 1000.0f;
    pose_skeleton((const void *)(uintptr_t)world, bones, rig.count, root, rotation, out);
    return true;
}

// A horse's skeleton. Unlike Link's it has no fixed size.
static bool horse_rig(uint64_t actor, uint64_t heap_size, uint64_t *skeleton, uint64_t *resource, unsigned *count) {
    RagdollRig rig = ragdoll_rig(actor, heap_size);
    *skeleton = rig.skeleton;
    *resource = rig.resource;
    *count = rig.count;
    return rig.count > SWMP_POSE_ROOTS && rig.count <= SWMP_HORSE_BONES &&
        heap_object(LD64(rig.skeleton + 0x20), heap_size, rig.count * 64) && guest_range(LD64(rig.resource + 0x18), rig.count * 0x50);
}

static int32_t horse_max_life(Cpu *cpu, uint64_t actor) {
    uint64_t table = LD64(actor), get = guest_range(table, HORSE_MAX_LIFE_SLOT + 8) ? LD64(table + HORSE_MAX_LIFE_SLOT) : 0;
    int32_t life = guest_range(get, 4) ? (int32_t)call(cpu, get, actor, 0, 0) : 0;
    return life > 0 && life < 1000000 ? life : 0;
}

static uint8_t horse_part(SwmpHorsePart part, uint64_t string) {
    uint64_t text = LD64(string + 8);
    return guest_range(text, 48) && memchr((const void *)(uintptr_t)text, 0, 48) ?
        swmp_horse_part_index(part, (const char *)(uintptr_t)text) : 0;
}

static void sample_horse(Cpu *cpu, SyncedHorse *h, uint64_t actor, const char *name, bool ridden, uint64_t heap_size) {
    SwmpHorseState *s = &h->state;
    s->actor = swmp_horse_part_index(SWMP_HORSE_PART_ACTOR, name);
    s->mane = horse_part(SWMP_HORSE_PART_MANE, actor + 0x910);
    s->reins = horse_part(SWMP_HORSE_PART_REINS, actor + 0x9c0);
    s->saddle = horse_part(SWMP_HORSE_PART_SADDLE, actor + 0xa18);
    s->flags = ridden ? SWMP_HORSE_RIDDEN : 0;
    s->placement = actor_placement(actor, heap_size);
    uint64_t controller = animation_controller(actor, heap_size);
    s->state = controller ? swmp_horse_part_index(SWMP_HORSE_PART_STATE, animation_state(cpu, controller, 0, 0)) : 0;
    const float *a = (const float *)(uintptr_t)(actor + 0x398);
    float m[16] = {a[0], a[4], a[8], 0, a[1], a[5], a[9], 0, a[2], a[6], a[10], 0}, q[4];
    matrix_rotation(m, q);
    s->rotation = swmp_pack_rotation(q);
    for (unsigned i = 0; i < 3; i++) s->position_mm[i] = (int32_t)lround((double)h->pos[i] * 1000);
    int32_t life = (int32_t)LD32(actor + HORSE_LIFE), max = horse_max_life(cpu, actor);
    s->health = life <= 0 ? 0 : !max || life >= max ? 255 : (uint8_t)(1 + (int64_t)life * 254 / max);
    h->life = life;
    float warp;
    memcpy(&warp, (const void *)(uintptr_t)(actor + 0x4f4), sizeof warp);
    s->warp_amount = warp > 0 && warp <= 1 ? (uint8_t)lroundf(warp * 255) : 0;
    uint64_t skeleton, resource;
    unsigned count;
    s->bone_count = 0;
    if (!horse_rig(actor, heap_size, &skeleton, &resource, &count)) return;
    const float (*world)[16] = (const void *)(uintptr_t)LD64(skeleton + 0x20);
    for (unsigned i = 0; i < SWMP_POSE_ROOTS; i++)
        if (!pose_root(world[i], h->pos, s->root_mm[i])) return;
    for (unsigned bone = 0; bone < count; bone++) {
        matrix_rotation(world[bone], q);
        s->bones[bone] = swmp_pack_rotation(q);
    }
    s->bone_count = (uint8_t)count;
}

static const SwmpHorseState *table_horse(const SwmpHorseTable *t, uint8_t origin, uint16_t id) {
    for (unsigned i = 0; i < t->count; i++)
        if (t->horses[i].origin == origin && t->horses[i].id == id) return &t->horses[i];
    return NULL;
}

static bool horse_table_fresh(const SwmpM1Roster *roster, uint8_t peer, uint32_t area, uint64_t now_ms) {
    const SwmpPeerHorses *t = &roster->horses[peer];
    return peer != roster->local_peer && roster->remotes.generation[peer] && t->received_at &&
        now_ms - t->received_at < SWMP_POSITION_TIMEOUT_MS && t->table.area_id == area;
}

// The newest claim on a horse among the peers' tables, and the peer that has it.
static const SwmpHorseState *find_horse(const SwmpM1Roster *roster, uint32_t area, uint64_t now_ms, uint8_t origin,
                                        uint16_t id, uint8_t *runner) {
    const SwmpHorseState *best = NULL;
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const SwmpHorseState *s = horse_table_fresh(roster, peer, area, now_ms) ?
            table_horse(&roster->horses[peer].table, origin, id) : NULL;
        if (!s || (best && (int8_t)(s->claim - best->claim) <= 0)) continue;
        best = s;
        *runner = peer;
    }
    return best;
}

static void queue_horse_tables(const SwmpM1Roster *roster, uint32_t area, uint64_t now_ms) {
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        if (!horse_table_fresh(roster, peer, area, now_ms)) {
            horse_table_count[peer] = 0;
            continue;
        }
        SwmpHorseTable *list = horse_tables[peer];
        unsigned *count = &horse_table_count[peer];
        const SwmpHorseTable *t = &roster->horses[peer].table;
        if (*count && (int32_t)(t->sampled_ms - list[*count - 1].sampled_ms) <= 0) {
            if (t->sampled_ms == list[*count - 1].sampled_ms) continue;
            *count = 0;  // that peer's clock started again
        }
        if (*count == HORSE_HISTORY) memmove(list, list + 1, --*count * sizeof *list);
        list[(*count)++] = *t;
    }
}

// The horse as its runner had it at the moment that peer's remote Link is shown at, so a rider and his horse match.
static bool horse_playback(uint8_t peer, uint8_t origin, uint16_t id, uint64_t now_ms, SwmpHorseState *out) {
    const SwmpHorseTable *list = horse_tables[peer];
    unsigned count = horse_table_count[peer];
    if (!count) return false;
    const RemotePlayback *track = &playback[peer];
    float at = (float)(int32_t)(list[count - 1].sampled_ms - list[0].sampled_ms);  // without a remote Link: the newest
    if (track->count) {
        const PlaybackSample *s = track->samples;
        at = (float)(int32_t)(s[0].snapshot.sampled_ms - list[0].sampled_ms);
        if (track->count > 1 && now_ms > s[0].play_at)
            at += fminf(1, (float)(now_ms - s[0].play_at) / (float)(s[1].play_at - s[0].play_at)) *
                (float)(int32_t)(s[1].snapshot.sampled_ms - s[0].snapshot.sampled_ms);
    }
    unsigned first = 0;
    while (first + 1 < count && (float)(int32_t)(list[first + 1].sampled_ms - list[0].sampled_ms) <= at) first++;
    const SwmpHorseState *a = table_horse(&list[first], origin, id);
    const SwmpHorseState *b = first + 1 < count ? table_horse(&list[first + 1], origin, id) : NULL;
    if (!a) a = b;
    if (!a) return false;
    *out = *a;
    if (!b || a == b) return true;
    float start = (float)(int32_t)(list[first].sampled_ms - list[0].sampled_ms);
    float t = (at - start) / (float)(int32_t)(list[first + 1].sampled_ms - list[first].sampled_ms), distance_sq = 0;
    for (unsigned i = 0; i < 3; i++) {
        float d = (b->position_mm[i] - a->position_mm[i]) / 1000.0f;
        distance_sq += d * d;
    }
    // The ancient saddle's warp is shown at its sample.
    if (!(t > 0) || distance_sq > horse_teleport * horse_teleport) return true;
    for (unsigned i = 0; i < 3; i++)
        out->position_mm[i] = (int32_t)lround(a->position_mm[i] + (double)t * (b->position_mm[i] - a->position_mm[i]));
    out->rotation = interpolate_rotation(a->rotation, b->rotation, t);
    out->warp_amount = (uint8_t)lroundf(a->warp_amount + t * (b->warp_amount - a->warp_amount));
    if (a->bone_count != b->bone_count) return true;
    for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++) {
        int16_t from = a->root_mm[i / 3][i % 3], to = b->root_mm[i / 3][i % 3];
        out->root_mm[i / 3][i % 3] = (int16_t)lroundf(from + t * (to - from));
    }
    for (unsigned bone = 0; bone < a->bone_count; bone++) out->bones[bone] = interpolate_rotation(a->bones[bone], b->bones[bone], t);
    return true;
}

static void show_horse(Cpu *source, SyncedHorse *h, uint64_t actor, const SwmpHorseState *s, uint64_t heap_size) {
    float q[4], m[16] = {0}, pos[3];
    for (unsigned i = 0; i < 3; i++) pos[i] = s->position_mm[i] / 1000.0f;
    swmp_unpack_rotation(s->rotation, q);
    rotation_matrix(q, m);
    Cpu cpu = *source;
    cpu.sp -= 0x40;
    float matrix[12];
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) matrix[row * 4 + column] = m[column * 4 + row];
        matrix[row * 4 + 3] = pos[row];
    }
    memcpy((void *)(uintptr_t)(cpu.sp + 0x10), matrix, sizeof matrix);
    publish_matrix(&cpu, actor, true);
    // Its own clip plays the hoofbeats and the mane's motion. The skeleton below replaces the pose.
    if (s->state && s->state != h->played && play_animation(source, actor, swmp_horse_part(SWMP_HORSE_PART_STATE, s->state), -1, -1))
        h->played = s->state;
    if (g_site.mp_warp_amount && (s->warp_amount || h->warping)) {
        set_warp_amount(source, actor, s->warp_amount);
        h->warping = s->warp_amount != 0;
    }
    if (s->warps != h->warps && g_site.mp_effect_emit) {
        Cpu emit = *source;
        emit.sp -= 0x40;
        uint64_t name = emit.sp + 0x10;
        strcpy((char *)(uintptr_t)name, s->warps & 1 ? "DLC_Horse_WarpDisappear" : "DLC_Horse_WarpAppear");
        emit.x[0] = actor;
        emit.x[1] = name;
        emit.x[2] = 2;
        emit.x[3] = 0;
        guest_call(&emit, g_site.mp_effect_emit);
    }
    h->warps = s->warps;

    uint64_t skeleton, resource;
    unsigned count, index = (unsigned)(h - synced_horses);
    if (!s->bone_count || !horse_rig(actor, heap_size, &skeleton, &resource, &count) || count != s->bone_count) return;
    const uint32_t *rotation[SWMP_HORSE_BONES];
    float root[SWMP_POSE_ROOTS][3], bones[SWMP_HORSE_BONES][16];
    for (unsigned bone = 0; bone < count; bone++) rotation[bone] = &s->bones[bone];
    for (unsigned i = 0; i < SWMP_POSE_ROOTS * 3; i++) root[i / 3][i % 3] = pos[i % 3] + s->root_mm[i / 3][i % 3] / 1000.0f;
    pose_skeleton((const void *)(uintptr_t)LD64(skeleton + 0x20), LD64(resource + 0x18), count, root, rotation, bones);
    set_posed_body(index, skeleton, resource, count, bones);
}

static SyncedHorse *synced_horse(uint8_t origin, uint16_t id) {
    for (unsigned i = 0; i < HORSE_COPIES; i++) {
        SyncedHorse *h = &synced_horses[i];
        if (h->used && h->keyed && h->state.origin == origin && h->state.id == id) return h;
    }
    return NULL;
}

static int horse_copy(uint8_t origin, uint16_t id) {
    for (int i = 0; i < (int)SWMP_MAX_PEERS; i++)
        if (horse_copies[i].requested && horse_copies[i].origin == origin && horse_copies[i].id == id) return i;
    return -1;
}

static void release_horse_copy(Cpu *cpu, unsigned i) {
    release_actor(cpu, horse_storage + i * SLOT_SIZE, horse_copies[i].live);
    horse_copies[i] = (HorseCopy){0};
}

static void remove_horse(Cpu *cpu, SyncedHorse *h, uint64_t actor, const char *reason) {
    LOG("[multiplayer] removing horse %u/%04x here (%s)\n", h->state.origin, h->state.id, reason);
    int copy = h->keyed ? horse_copy(h->state.origin, h->state.id) : -1;
    if (copy >= 0) release_horse_copy(cpu, (unsigned)copy);
    else if (actor) call(cpu, g_site.mp_presence_delete, actor, 2, 0);
    forget_horse(h);
}

// Another player's registered horse obeys at once here, as one with a name does: its riding unit is tamed (1 at +0x18c),
// which takes away bit 10 of its state (bucking), and it has the full bond.
static void tame_horse(Cpu *source, uint64_t actor, uint64_t heap_size) {
    uint64_t unit = LD64(actor + HORSE_UNIT);
    if (!heap_object(unit, heap_size, 0x198)) return;
    if (LD32(unit + 0x18c) == 1 && !(LD32(unit + 0x188) & 0x400)) return;
    ST32(unit + 0x18c, 1);
    ST32(unit + 0x188, LD32(unit + 0x188) & ~0x400u);
    uint64_t table = LD64(unit), set = guest_range(table, HORSE_BOND_SLOT + 8) ? LD64(table + HORSE_BOND_SLOT) : 0;
    if (!guest_range(set, 4)) return;
    Cpu cpu = *source;
    cpu.x[0] = unit;
    cpu.v[0] = UINT32_C(0x3f800000);
    guest_call(&cpu, set);
}

// The prompts an actor offers (getting on, soothing) are its attention clients: a list at +0x5d8 with their switches.
static void close_horse(SyncedHorse *h, uint64_t actor, bool close, uint64_t heap_size) {
    uint64_t list = LD64(actor + 0x5d8);
    unsigned count = heap_object(list, heap_size, 0x20) ? LD32(list + 0x10) : 0;
    uint64_t clients = count && count <= 32 ? LD64(list + 0x18) : 0;
    if (!heap_object(clients, heap_size, count * 0x68) || (!close && !h->closed)) return;
    for (unsigned i = 0; i < count; i++) {
        uint64_t enabled = clients + i * 0x68 + 0x60;
        if (close && LD8(enabled)) {
            h->open_mask |= 1u << i;
            ST8(enabled, 0);
        } else if (!close && (h->open_mask & (1u << i))) {
            ST8(enabled, 1);
        }
    }
    if (!close) h->open_mask = 0;
    h->closed = close;
}

static void poll_horse_copies(Cpu *cpu, uint64_t now, uint64_t heap_size) {
    for (unsigned i = 0; i < SWMP_MAX_PEERS; i++) {
        HorseCopy *copy = &horse_copies[i];
        if (!copy->requested) continue;
        uint64_t addr = horse_storage + i * SLOT_SIZE;
        if (copy->live) {
            uint64_t actor = resolve(cpu, addr);
            bool gone = !actor || LD8(actor + 0x64) == 3;
            call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            if (!gone) continue;
            LOG("[multiplayer] the copy of horse %u/%04x is gone\n", copy->origin, copy->id);
            SyncedHorse *h = synced_horse(copy->origin, copy->id);
            if (h) forget_horse(h);
            release_horse_copy(cpu, i);
        } else if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
            copy->live = retain_actor(cpu, addr);
            uint64_t actor = copy->live ? resolve(cpu, addr) : 0;
            SyncedHorse *h = NULL;
            for (unsigned k = 0; actor && !h && k < HORSE_COPIES; k++) if (!synced_horses[k].used) h = &synced_horses[k];
            if (h) {
                *h = (SyncedHorse){.used = true, .keyed = true, .copy = true, .ref = item_ref(actor, heap_size),
                                   .found_at = now, .seen_at = now, .entry_at = now, .runner = SWMP_UNASSIGNED_PEER};
                h->state.origin = copy->origin;
                h->state.id = copy->id;
                h->life = (int32_t)LD32(actor + HORSE_LIFE);
                hold_horse(h, actor, true);
            }
            if (actor) call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
            if (!h) release_horse_copy(cpu, i);
        } else if (now >= copy->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
            LOG("[multiplayer] horse %u/%04x could not be created\n", copy->origin, copy->id);
            release_horse_copy(cpu, i);
        }
    }
}

typedef struct {
    struct { uint64_t actor; const char *name; ItemRef ref; float pos[3]; bool other_rider; } found[HORSE_COPIES];
    unsigned count;
    // Manes, saddles and reins: actors of their own that the game keeps on a horse's bones.
    struct { uint64_t actor; float pos[3]; } gear[HORSE_GEAR];
    unsigned gear_count;
    uint64_t player, heap_size;
    float origin[3];
} HorseScan;

static bool horse_gear_name(const char *name) {
    return !strncmp(name, "Horse_Link_Mane", 15) || !strncmp(name, "GameRomHorseSaddle", 18) ||
        !strncmp(name, "GameRomHorseReins", 17);
}

// The gear that sits on a held horse moves with the pose it shows.
static void pose_horse_gear(const HorseScan *scan, unsigned index, uint64_t horse) {
    uint64_t actors[HORSE_GEAR];
    unsigned count = 0;
    float pos[3];
    actor_position(horse, pos);
    for (unsigned g = 0; g < scan->gear_count; g++) {
        float d = distance_sq3(scan->gear[g].pos, pos);
        if (!(d < horse_gear_radius * horse_gear_radius)) continue;
        bool nearer = false;  // gear belongs to the nearest horse
        for (unsigned k = 0; k < scan->count && !nearer; k++)
            nearer = scan->found[k].actor != horse && distance_sq3(scan->gear[g].pos, scan->found[k].pos) < d;
        if (!nearer) actors[count++] = scan->gear[g].actor;
    }
    set_posed_parts(index, actors, count, scan->heap_size);
}

static void scan_horse(uint64_t actor, const char *name, void *context) {
    HorseScan *scan = context;
    if (horse_gear_name(name) && scan->gear_count < HORSE_GEAR && heap_object(actor, scan->heap_size, 0x4e8)) {
        actor_position(actor, scan->gear[scan->gear_count].pos);
        if (distance_sq3(scan->gear[scan->gear_count].pos, scan->origin) < horse_scan_radius * horse_scan_radius)
            scan->gear[scan->gear_count++].actor = actor;
        return;
    }
    if (!horse_name(name) || scan->count == HORSE_COPIES || !heap_object(actor, scan->heap_size, 0xc18) ||
        !swmp_horse_part_index(SWMP_HORSE_PART_ACTOR, name)) return;
    float pos[3];
    actor_position(actor, pos);
    if (!(distance_sq3(pos, scan->origin) < horse_scan_radius * horse_scan_radius)) return;
    // An enemy or an NPC on a horse is attached to it like Link: it stays their native horse.
    uint64_t rider = LD64(actor + 0x88);
    unsigned i = scan->count++;
    scan->found[i].actor = actor;
    scan->found[i].name = name;
    scan->found[i].ref = item_ref(actor, scan->heap_size);
    memcpy(scan->found[i].pos, pos, sizeof pos);
    const char *rider_name = rider && rider != scan->player ? actor_name(rider, scan->heap_size) : NULL;
    scan->found[i].other_rider = rider_name && (!strncmp(rider_name, "Enemy_", 6) || !strncmp(rider_name, "Npc_", 4));
}

static uint64_t linked_actor(uint64_t link, uint64_t heap_size) {
    uint64_t unit = LD64(link);
    uint64_t actor = heap_object(unit, heap_size, 0x50) && LD32(unit + 0x40) == LD32(link + 8) ? LD64(unit + 0x48) : 0;
    return heap_object(actor, heap_size, 0x7c) ? actor : 0;
}

static bool whistling(uint16_t action) {
    return action == SWMP_PROXY_WHISTLE || action == SWMP_PROXY_WHISTLE_CROUCH || action == SWMP_PROXY_WHISTLE_MOVE ||
        action == SWMP_PROXY_WHISTLE_CROUCH_MOVE;
}

static void run_horse(SyncedHorse *h, uint64_t actor, uint8_t local_peer, uint8_t claim, const char *reason) {
    close_horse(h, actor, false, kernel_heap_size());
    LOG("[multiplayer] this game runs horse %u/%04x (%s)\n", h->state.origin, h->state.id, reason);
    hold_horse(h, actor, false);
    h->runner = local_peer;
    h->state.claim = claim;
    h->played = 0;
}

// The game stops horses that are far from its player, from about 35 m. Then a closer player's game runs them.
static bool horse_runner_away(const SwmpM1Roster *roster, uint8_t runner, const SwmpPlayerSnapshot *local,
                              const float pos[3], uint64_t now_ms) {
    const SwmpPosition *p = &roster->positions[runner];
    if (!swmp_position_fresh(p, now_ms) || p->snapshot.area_id != local->area_id) return false;
    return distance_sq3(snapshot_pose(&p->snapshot).position, pos) > horse_away_radius * horse_away_radius;
}

static void update_horses(Cpu *cpu, uint64_t player, uint64_t context, const SwmpM1Roster *roster,
                          const SwmpPlayerSnapshot *local, uint64_t now, bool reset) {
    if (!g_site.mp_actor_ai || !g_site.mp_horse_manager || strcmp(g_game_version, "1.9.0")) return;
    uint64_t heap_size = kernel_heap_size(), now_ms = now / UINT64_C(1000000);
    if (reset || !player || !context) {
        for (unsigned i = 0; i < SWMP_MAX_PEERS; i++)
            if (horse_copies[i].requested) release_horse_copy(cpu, i);
        for (unsigned i = 0; i < HORSE_COPIES; i++)
            if (synced_horses[i].used) forget_horse(&synced_horses[i]);
        memset(horse_table_count, 0, sizeof horse_table_count);
        swmp_m1_publish_horses(roster->lobby_generation, NULL);
        return;
    }
    if (!horse_storage && !(horse_storage = actor_slots_alloc())) return;
    uint8_t me = roster->local_peer;
    queue_horse_tables(roster, local->area_id, now_ms);
    poll_horse_copies(cpu, now, heap_size);
    bool attacking = local->weapon_blur || (local_detonated_at && now - local_detonated_at < horse_attack_ns);
    for (unsigned i = 0; i < SWMP_ITEM_SLOTS; i++) attacking |= local_items[i].arrow != SWMP_ARROW_NONE && !local_items[i].landed;
    if (attacking) horse_attacked_at = now;

    HorseScan scan = {.player = player, .heap_size = heap_size};
    for (unsigned i = 0; i < 3; i++) scan.origin[i] = local->position_mm[i] / 1000.0f;
    each_actor(player, heap_size, scan_horse, &scan);
    uint64_t manager = LD64(g_site.mp_horse_manager), mount = ridden_horse(player, heap_size);
    if (!heap_object(manager, heap_size, 0x280)) manager = 0;
    uint64_t own = manager ? linked_actor(manager + HORSE_OWN_LINK, heap_size) : 0;
    uint64_t last = manager ? linked_actor(manager + HORSE_LAST_LINK, heap_size) : 0;
    // The manager keeps one Giant Horse and one royal white horse, and removes the one it knows as another is made.
    // Two players can each have theirs, so it forgets them.
    for (unsigned link = HORSE_LARGE_LINK; manager && link <= HORSE_ROYAL_LINK; link += HORSE_ROYAL_LINK - HORSE_LARGE_LINK)
        if (linked_actor(manager + link, heap_size)) call(cpu, g_site.actor_index_release, manager + link, 0, 0);

    for (unsigned n = 0; n < scan.count; n++) {
        uint64_t actor = scan.found[n].actor;
        SyncedHorse *h = NULL, *available = NULL;
        for (unsigned i = 0; i < HORSE_COPIES; i++) {
            if (synced_horses[i].used && same_item(synced_horses[i].ref, scan.found[n].ref)) h = &synced_horses[i];
            else if (!synced_horses[i].used && !available) available = &synced_horses[i];
        }
        if (scan.found[n].other_rider) {
            if (h) forget_horse(h);
            continue;
        }
        if (!h) {
            if (!available) continue;
            // The copies made here are added as they become ready.
            bool pending = false;
            for (unsigned i = 0; i < SWMP_MAX_PEERS; i++) pending |= horse_copies[i].requested && !horse_copies[i].live;
            if (pending && actor != own && actor != mount) continue;
            h = available;
            *h = (SyncedHorse){.used = true, .ref = scan.found[n].ref, .found_at = now, .runner = SWMP_UNASSIGNED_PEER};
        }
        h->seen_at = now;
        memcpy(h->pos, scan.found[n].pos, sizeof h->pos);
        uint8_t runner = SWMP_UNASSIGNED_PEER;
        if (!h->keyed) {
            uint32_t placement = actor_placement(actor, heap_size);
            const SwmpHorseState *match = NULL;
            bool herd = false;
            for (uint8_t peer = 0; peer < SWMP_MAX_PEERS && actor != own; peer++) {
                if (!horse_table_fresh(roster, peer, local->area_id, now_ms)) continue;
                const SwmpHorseTable *t = &roster->horses[peer].table;
                for (unsigned i = 0; i < t->count; i++) {
                    float at[3];
                    for (unsigned k = 0; k < 3; k++) at[k] = t->horses[i].position_mm[k] / 1000.0f;
                    if (placement && t->horses[i].placement == placement) match = &t->horses[i];
                    herd |= !t->horses[i].registered && distance_sq3(at, h->pos) < horse_wild_radius * horse_wild_radius;
                }
            }
            if (actor == own) {
                h->keyed = true;
                h->state.origin = me;
                h->state.id = SWMP_HORSE_OWN_ID;
                h->state.registered = me + 1;
                if (!find_horse(roster, local->area_id, now_ms, me, SWMP_HORSE_OWN_ID, &runner))
                    run_horse(h, actor, me, ++own_horse_claim, "registered here");
            } else if (match) {
                h->keyed = true;
                h->state = *match;
            } else if (framepace_in_event()) {
                continue;
            } else if (herd && actor != mount && !placement) {
                // Each game makes its own random herd. Everyone uses the one that was here first.
                remove_horse(cpu, h, actor, "a peer has this herd");
                continue;
            } else if (actor == mount || now - h->found_at >= horse_claim_ns + me * horse_order_ns) {
                h->keyed = true;
                h->state.origin = me;
                if (!++next_horse_id || (next_horse_id & SWMP_HORSE_OWN_ID)) next_horse_id = 1;
                h->state.id = next_horse_id;
                run_horse(h, actor, me, 0, "wild");
            } else {
                continue;
            }
        } else if (actor == own && h->state.id != SWMP_HORSE_OWN_ID) {
            // A wild horse that Link just registered.
            h->state.origin = me;
            h->state.id = SWMP_HORSE_OWN_ID;
            h->state.registered = me + 1;
            run_horse(h, actor, me, ++own_horse_claim, "registered here");
        }

        const SwmpHorseState *entry = find_horse(roster, local->area_id, now_ms, h->state.origin, h->state.id, &runner);
        if (entry) h->entry_at = now;
        bool running = h->runner == me;
        if (running && entry) {
            int newer = (int8_t)(entry->claim - h->state.claim);
            if (actor != mount && (newer > 0 || (!newer && runner < me))) {
                LOG("[multiplayer] peer %u runs horse %u/%04x\n", runner, h->state.origin, h->state.id);
                running = false;
            }
        } else if (!running) {
            uint8_t claim = (uint8_t)((entry ? entry->claim : h->state.claim) + 1);
            bool calls = h->state.id == SWMP_HORSE_OWN_ID && h->state.origin == me && whistling(local->action) &&
                !(entry && (entry->flags & SWMP_HORSE_RIDDEN));
            if (actor == mount && !(entry && (entry->flags & SWMP_HORSE_RIDDEN)))
                running = true, run_horse(h, actor, me, claim, "Link rides it");
            else if (calls)
                running = true, run_horse(h, actor, me, claim, "Link calls it");
            else if (entry && !(entry->flags & (SWMP_HORSE_RIDDEN | SWMP_HORSE_REMOVED)) && entry->health &&
                     horse_runner_away(roster, runner, local, h->pos, now_ms) &&
                     distance_sq3(h->pos, scan.origin) < horse_take_radius * horse_take_radius)
                running = true, run_horse(h, actor, me, claim, "Link is closer");
            else if (!entry && now - h->entry_at >= horse_lost_ns + me * horse_order_ns) {
                uint8_t owner = h->state.registered ? (uint8_t)(h->state.registered - 1) : me;
                if (owner != me && !roster->remotes.generation[owner]) {
                    if (actor != mount) remove_horse(cpu, h, actor, "its player left");
                    continue;
                }
                running = true, run_horse(h, actor, me, claim, "its game left the area");
            }
        }
        if (h->state.id == SWMP_HORSE_OWN_ID && h->state.origin == me) own_horse_claim = h->state.claim;

        bool foreign = h->state.registered && h->state.registered != me + 1;
        if (foreign && actor == last) {
            call(cpu, g_site.actor_index_release, manager + HORSE_LAST_LINK, 0, 0);
            last = 0;
        }
        if (foreign) tame_horse(cpu, actor, heap_size);
        if (running) {
            h->runner = me;
            // Without PvP, Link can't hurt another player's horse while his game runs it either.
            if (foreign && !pvp_on && now - horse_attacked_at < horse_attack_ns && (int32_t)LD32(actor + HORSE_LIFE) < h->life)
                ST32(actor + HORSE_LIFE, (uint32_t)h->life);
            // The native warp fades it out from visible, moves it, and fades it in from hidden.
            uint8_t amount = h->state.warp_amount;
            sample_horse(cpu, h, actor, scan.found[n].name, actor == mount, heap_size);
            if (!amount && h->state.warp_amount && h->state.warp_amount < 200) {
                h->state.warps = (uint8_t)((h->state.warps | 1) + (h->state.warps & 1) * 2);
            } else if (amount >= 200 && h->state.warp_amount < amount) {
                h->state.warps = (uint8_t)((h->state.warps | 1) + 1);
                h->warped_at = now;
            }
            if (h->warped_at && now - h->warped_at < horse_warped_ns) h->state.flags |= SWMP_HORSE_WARPED;
            continue;
        }
        if (!entry) {
            if (!h->held) hold_horse(h, actor, true);
            continue;
        }
        if (entry->flags & SWMP_HORSE_REMOVED) {
            if (actor != own && actor != mount) remove_horse(cpu, h, actor, "its game removed it");
            continue;
        }
        bool same_look = !h->copy || h->runner == SWMP_UNASSIGNED_PEER ||
            (entry->actor == h->state.actor && entry->mane == h->state.mane && entry->saddle == h->state.saddle &&
             entry->reins == h->state.reins);
        if (!same_look && actor != mount) {
            remove_horse(cpu, h, actor, "its look changed");
            continue;
        }
        if (h->runner == SWMP_UNASSIGNED_PEER) {
            h->warps = entry->warps;
            if ((entry->flags & SWMP_HORSE_WARPED) && h->copy) h->warps--;
            h->life = (int32_t)LD32(actor + HORSE_LIFE);
        }
        close_horse(h, actor, (entry->flags & SWMP_HORSE_RIDDEN) || !entry->health, heap_size);
        if (!h->held) hold_horse(h, actor, true);
        h->runner = runner;
        h->state = *entry;

        // What Link does to it here goes to its game. Anything else that hurts this copy did not happen.
        int32_t life = (int32_t)LD32(actor + HORSE_LIFE), max = horse_max_life(cpu, actor);
        if (life < h->life && max && now - horse_attacked_at < horse_attack_ns && (!foreign || pvp_on)) {
            long damage = lroundf((h->life - life) * 255.0f / max);
            SwmpHorseHit hit = {.target = runner, .origin = entry->origin, .id = entry->id,
                                .damage = (uint8_t)(damage < 1 ? 1 : damage > 255 ? 255 : damage)};
            swmp_m1_send_horse_hit(roster->lobby_generation, &hit);
            LOG("[multiplayer] hit horse %u/%04x of peer %u for %u\n", hit.origin, hit.id, runner, hit.damage);
        }
        if (max) {
            h->life = entry->health ? (int32_t)(((int64_t)entry->health * max + 254) / 255) : 1;
            if (life != h->life) ST32(actor + HORSE_LIFE, (uint32_t)h->life);
        }
        SwmpHorseState shown;
        if (horse_playback(runner, entry->origin, entry->id, now_ms, &shown)) {
            show_horse(cpu, h, actor, &shown, heap_size);
            pose_horse_gear(&scan, (unsigned)(h - synced_horses), actor);
        }
    }

    SwmpHorseHit hits[SWMP_HORSE_HIT_QUEUE];
    unsigned hit_count = swmp_m1_take_horse_hits(roster->lobby_generation, hits);
    for (unsigned i = 0; i < hit_count; i++) {
        SyncedHorse *h = synced_horse(hits[i].origin, hits[i].id);
        if (!h || h->runner != me || h->seen_at != now ||
            (h->state.registered && h->state.registered != hits[i].attacker + 1 && !pvp_on)) continue;
        uint64_t actor = item_actor(h->ref, heap_size);
        int32_t max = actor ? horse_max_life(cpu, actor) : 0, life = max ? (int32_t)LD32(actor + HORSE_LIFE) : 0;
        if (life <= 0) continue;
        int32_t damage = (int32_t)(((int64_t)hits[i].damage * max + 254) / 255);
        ST32(actor + HORSE_LIFE, (uint32_t)(damage < life ? life - damage : 0));
        // At no life left the native AI kills it (the manager notes it for the Horse God). Without a native hit to look
        // at, that death has no animation of its own.
        if (damage >= life) play_animation(cpu, actor, "Dead", -1, -1);
        else if (actor != mount) play_animation(cpu, actor, "Damage", -1, -1);
        LOG("[multiplayer] peer %u hit horse %u/%04x: life %d to %d\n", hits[i].attacker, hits[i].origin, hits[i].id, life,
            (int32_t)LD32(actor + HORSE_LIFE));
    }

    SwmpHorseTable table = {.peer = me, .area_id = local->area_id, .sampled_ms = local->sampled_ms};
    for (unsigned i = 0; i < HORSE_COPIES; i++) {
        SyncedHorse *h = &synced_horses[i];
        if (!h->used) continue;
        if (h->seen_at != now && !h->removed) {
            // It went away beside Link: boarded, dead or warped. Farther off, the game only unloaded it.
            if (h->keyed && h->runner == me && distance_sq3(h->pos, scan.origin) < horse_near_radius * horse_near_radius) {
                LOG("[multiplayer] horse %u/%04x is gone here\n", h->state.origin, h->state.id);
                h->removed = true;
                h->removed_at = now;
                h->state.flags = SWMP_HORSE_REMOVED;
                h->state.bone_count = 0;
                h->ref = (ItemRef){0};
            } else if (now - h->seen_at >= horse_lost_ns || h->runner == me) {
                if (h->keyed) LOG("[multiplayer] horse %u/%04x unloaded here\n", h->state.origin, h->state.id);
                forget_horse(h);
                continue;
            }
        }
        if (h->removed && (now - h->removed_at >= horse_removed_ns || (own && h->state.id == SWMP_HORSE_OWN_ID))) {
            forget_horse(h);
            continue;
        }
        if (!h->keyed || h->runner != me || table.count == SWMP_HORSE_SLOTS) continue;
        bool watched = false;
        for (uint8_t peer = 0; peer < SWMP_MAX_PEERS && !watched; peer++) {
            const SwmpPosition *p = &roster->positions[peer];
            if (peer == me || !roster->remotes.generation[peer] || p->snapshot.area_id != local->area_id ||
                !swmp_position_fresh(p, now_ms)) continue;
            Pose at = snapshot_pose(&p->snapshot);
            watched = distance_sq3(at.position, h->pos) < horse_keep_radius * horse_keep_radius;
        }
        SwmpHorseState *out = &table.horses[table.count++];
        *out = h->state;
        if (!watched) out->bone_count = 0;  // nobody sees its pose
    }
    swmp_m1_publish_horses(roster->lobby_generation, &table);

    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        if (!horse_table_fresh(roster, peer, local->area_id, now_ms)) continue;
        for (unsigned i = 0; i < roster->horses[peer].table.count; i++) {
            const SwmpHorseState *s = &roster->horses[peer].table.horses[i];
            uint8_t runner;
            if (s->flags & SWMP_HORSE_REMOVED || (s->origin == me && s->id == SWMP_HORSE_OWN_ID && own) ||
                find_horse(roster, local->area_id, now_ms, s->origin, s->id, &runner) != s) continue;
            float at[3];
            for (unsigned k = 0; k < 3; k++) at[k] = s->position_mm[k] / 1000.0f;
            float distance_sq = distance_sq3(at, scan.origin);
            SyncedHorse *h = synced_horse(s->origin, s->id);
            int copy = horse_copy(s->origin, s->id);
            if (copy >= 0 && distance_sq > horse_keep_radius * horse_keep_radius) {
                uint64_t actor = h ? item_actor(h->ref, heap_size) : 0;
                if (actor && actor == mount) continue;
                if (h) forget_horse(h);
                release_horse_copy(cpu, (unsigned)copy);
                continue;
            }
            if (h || copy >= 0 || distance_sq > horse_show_radius * horse_show_radius || framepace_in_event() ||
                framepace_paused()) continue;
            int slot = -1;
            for (int k = 0; k < (int)SWMP_MAX_PEERS; k++) if (!horse_copies[k].requested) slot = k;
            // A placed one loads here by itself.
            bool placed_here = false;
            for (unsigned k = 0; k < HORSE_COPIES && s->placement; k++)
                placed_here |= synced_horses[k].used && synced_horses[k].state.placement == s->placement;
            HorseLook look;
            snprintf(look.actor, sizeof look.actor, "%s", swmp_horse_part(SWMP_HORSE_PART_ACTOR, s->actor));
            snprintf(look.mane, sizeof look.mane, "%s", swmp_horse_part(SWMP_HORSE_PART_MANE, s->mane));
            snprintf(look.saddle, sizeof look.saddle, "%s", swmp_horse_part(SWMP_HORSE_PART_SADDLE, s->saddle));
            snprintf(look.reins, sizeof look.reins, "%s", swmp_horse_part(SWMP_HORSE_PART_REINS, s->reins));
            if (slot < 0 || placed_here || !*look.actor) continue;
            float q[4], m[16];
            swmp_unpack_rotation(s->rotation, q);
            rotation_matrix(q, m);
            if (!request_horse(cpu, horse_storage + slot * SLOT_SIZE, context, at, atan2f(m[8], m[10]), &look)) continue;
            horse_copies[slot] = (HorseCopy){.requested = true, .id = s->id, .origin = s->origin, .deadline = now + request_ns};
            LOG("[multiplayer] making horse %u/%04x of peer %u: %s %s %s %s\n", s->origin, s->id, peer, look.actor, look.mane,
                look.saddle, look.reins);
        }
    }
}

// ---- PvP (1.9.0, the host's "Players can damage each other"). The attacker's game finds its hits on the other
// players' remote Links: a weapon swing (while its native trail plays), an arrow it shot, a magic rod's bullet. It
// sends each hit through the host, and the target's own game applies it to its Link natively: the damage and flinch
// through Link's damage component, and an element through the burst an elemental Chuchu leaves (fire, ice, shock).
// The other peers show the element on the target's remote Link. A burst near another player (an elemental or Bomb
// Arrow, a rod's bullet) is a splash: that player's game plays the native burst there, and only the burst hurts him.
// The target's armor takes its defense off the weapon's damage, and the attacker sees a spark and, for a swing, a
// hit stop. Without PvP nothing a peer does hurts Link: there is no detection, the host passes no hit on, and another
// player's bomb plays its blast without the Explode bullet.

// A remote Link's body: a capsule over the snapshot position. The proxy's target capsule is 0.35 m wide.
static const float pvp_body_low = 0.25f, pvp_body_high = 1.55f, pvp_body_radius = 0.45f;
// A swing reaches this far from the hand: one-handed, two-handed, spear.
static const float pvp_reach[SWMP_GEAR_FAMILY_COUNT] = {
    [SWMP_GEAR_FAMILY_SWORD] = 1.1f, [SWMP_GEAR_FAMILY_LSWORD] = 1.5f, [SWMP_GEAR_FAMILY_SPEAR] = 2.0f,
};
// A target is hit at most this often, whatever hits it.
static const uint64_t pvp_hit_gap_ns = UINT64_C(250000000);
// A hit that arrives while Link cannot take it (paused, in an event) waits this long.
static const uint64_t pvp_pending_ns = UINT64_C(10000000000);
// An element's burst hits Link first: the weapon's damage would start his invincibility and the burst would not burn,
// freeze or shock him. The damage follows once he can take it again.
static const uint64_t pvp_element_damage_ns = UINT64_C(1500000000);
// How long the other peers show a hit's element on the target's remote Link.
static const uint64_t pvp_effect_ns = UINT64_C(3000000000);
// A rod's bullet is Link's when it appears this close to his weapon hand while he holds a rod, and its first step
// leads away from him (a Wizzrobe's bullet coming at him does not). It is followed this long.
static const float pvp_rod_spawn_m = 2.5f;
static const uint64_t pvp_rod_life_ns = UINT64_C(6000000000);
// A burst reaches a player whose body is this close: a Bomb Arrow's blast, the other elements. The target's game plays
// the native burst at the same spot, and its own reach decides whether Link is caught.
static const float pvp_splash_blast_m = 4.0f, pvp_splash_m = 3.0f;
// A landed swing holds the attacker's world this long (framepace_hit_stop).
static const uint64_t pvp_hit_stop_ns = UINT64_C(100000000);

enum { PVP_BULLETS = 8, PVP_PENDING = 8, PVP_BURSTS = SWMP_MAX_PEERS };

static struct {
    uint8_t swing_hits;           // the targets this swing already hit
    uint8_t swing_activation;     // the clip instance of that swing
    bool swinging;
    float hand[3];                // the weapon hand at the last update of the swing
    uint64_t last_hit[SWMP_MAX_PEERS];
    uint16_t bow_attack;          // the equipped bow's attack, for the arrows it shot
    struct {
        ItemRef ref;
        SwmpPvpElement element;
        float from[3], step[3], link[3];  // link: Link when it appeared
        uint8_t hit_peers;
        bool confirmed;                   // its first step led away from Link: it is his
        uint64_t seen_at;
    } bullets[PVP_BULLETS];
    ItemRef rejected[PVP_BULLETS];  // bullets that came at Link: not taken again
    unsigned next_rejected;
    struct {
        SwmpPlayerHit hit;
        uint64_t at, damage_at;  // damage_at: an element's burst played, the damage comes then
    } pending[PVP_PENDING];
    uint64_t burst_storage;
    Explosion bursts[PVP_BURSTS];
    struct {
        EffectHandle effect;
        uint64_t generation, until;
    } shown[SWMP_MAX_PEERS];
} pvp;

static void pvp_reset(void) {
    pvp_on = false;
    memset(&pvp, 0, sizeof pvp);
    memset(released_arrows, 0, sizeof released_arrows);
    local_bow_arrow = last_bow_arrow = (ItemRef){0};
}

// The closest points of segments a0-a1 and b0-b1: the squared distance, and the point on a.
static float segment_distance_sq(const float a0[3], const float a1[3], const float b0[3], const float b1[3],
                                 float closest[3]) {
    float d1[3], d2[3], r[3];
    for (unsigned i = 0; i < 3; i++) d1[i] = a1[i] - a0[i], d2[i] = b1[i] - b0[i], r[i] = a0[i] - b0[i];
    float a = d1[0] * d1[0] + d1[1] * d1[1] + d1[2] * d1[2], e = d2[0] * d2[0] + d2[1] * d2[1] + d2[2] * d2[2];
    float f = d2[0] * r[0] + d2[1] * r[1] + d2[2] * r[2];
    float sa = 0, tb = 0;
    if (a <= 1e-8f && e <= 1e-8f) {
        sa = tb = 0;
    } else if (a <= 1e-8f) {
        tb = fminf(fmaxf(f / e, 0), 1);
    } else {
        float c = d1[0] * r[0] + d1[1] * r[1] + d1[2] * r[2];
        if (e <= 1e-8f) {
            sa = fminf(fmaxf(-c / a, 0), 1);
        } else {
            float b = d1[0] * d2[0] + d1[1] * d2[1] + d1[2] * d2[2], denom = a * e - b * b;
            sa = denom > 1e-8f ? fminf(fmaxf((b * f - c * e) / denom, 0), 1) : 0;
            tb = (b * sa + f) / e;
            if (tb < 0) tb = 0, sa = fminf(fmaxf(-c / a, 0), 1);
            else if (tb > 1) tb = 1, sa = fminf(fmaxf((b - c) / a, 0), 1);
        }
    }
    float distance_sq = 0;
    for (unsigned i = 0; i < 3; i++) {
        float pa = a0[i] + d1[i] * sa, pb = b0[i] + d2[i] * tb;
        closest[i] = pa;
        distance_sq += (pa - pb) * (pa - pb);
    }
    return distance_sq;
}

// The first shown remote Link outside skip whose body the segment passes within reach of, or -1.
static int pvp_target(const float from[3], const float to[3], float reach, uint8_t skip, float at[3]) {
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const Placeholder *slot = &slots[peer];
        if (!slot->generation || !slot->visible || !slot->proxy || (skip & (1u << peer))) continue;
        const float *feet = slot->applied.position;
        float low[3] = {feet[0], feet[1] + pvp_body_low, feet[2]}, high[3] = {feet[0], feet[1] + pvp_body_high, feet[2]};
        float radius = pvp_body_radius + reach;
        if (segment_distance_sq(from, to, low, high, at) <= radius * radius) return peer;
    }
    return -1;
}

static void send_pvp_hit(Cpu *cpu, uint8_t target, SwmpPvpElement element, SwmpPvpSource source, unsigned damage,
                         const float at[3], uint64_t now);

// A burst at `at` reaches every shown remote Link outside skip (the ones it hit directly) whose body is close enough.
static void send_pvp_splash(Cpu *cpu, SwmpPvpElement element, const float at[3], uint8_t skip, uint64_t now) {
    if (!pvp_on || !element || !valid_position(at)) return;
    float reach = element == SWMP_PVP_ELEMENT_BLAST ? pvp_splash_blast_m : pvp_splash_m, closest[3];
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        const Placeholder *slot = &slots[peer];
        if (!slot->generation || !slot->visible || !slot->proxy || (skip & (1u << peer))) continue;
        const float *feet = slot->applied.position;
        float low[3] = {feet[0], feet[1] + pvp_body_low, feet[2]}, high[3] = {feet[0], feet[1] + pvp_body_high, feet[2]};
        float radius = pvp_body_radius + reach;
        if (segment_distance_sq(at, at, low, high, closest) <= radius * radius)
            send_pvp_hit(cpu, peer, element, SWMP_PVP_SOURCE_SPLASH, 0, at, now);
    }
}

static SwmpPvpElement arrow_element(SwmpArrow arrow) {
    static const SwmpPvpElement elements[SWMP_ARROW_COUNT] = {
        [SWMP_ARROW_FIRE] = SWMP_PVP_ELEMENT_FIRE, [SWMP_ARROW_ICE] = SWMP_PVP_ELEMENT_ICE,
        [SWMP_ARROW_SHOCK] = SWMP_PVP_ELEMENT_SHOCK, [SWMP_ARROW_BOMB] = SWMP_PVP_ELEMENT_BLAST,
    };
    return arrow < SWMP_ARROW_COUNT ? elements[arrow] : SWMP_PVP_ELEMENT_NONE;
}

// An elemental or Bomb Arrow burst where it went: the players near it, but not the one it hit, are splashed.
static void splash_arrow(Cpu *cpu, const LocalItem *item, uint64_t now) {
    send_pvp_splash(cpu, arrow_element(item->arrow), item->hit_from, item->hit_peers, now);
}

// An arrow Link shot passes from where it was last update to pos. One that went (it stuck in something, or burst)
// passes pos == NULL: it may have hit within the step after its last sample.
// An arrow that moved less than this in one update has come to rest.
static const float arrow_rest_m = 0.02f;

static void test_arrow_hits(Cpu *cpu, LocalItem *item, const float *pos, uint64_t now) {
    if (item->landed) return;
    if (pos) {
        float moved_sq = 0;
        for (unsigned axis = 0; axis < 3; axis++)
            moved_sq += (pos[axis] - item->hit_from[axis]) * (pos[axis] - item->hit_from[axis]);
        if (moved_sq < arrow_rest_m * arrow_rest_m) {
            item->landed = true;
            memset(item->step, 0, sizeof item->step);
            LOG("[multiplayer] local arrow %u landed at %.2f, %.2f, %.2f\n", item->instance, pos[0], pos[1], pos[2]);
            return;
        }
    }
    float end[3];
    for (unsigned axis = 0; axis < 3; axis++) end[axis] = pos ? pos[axis] : item->hit_from[axis] + item->step[axis];
    if (pvp_on && item->arrow) {
        float at[3];
        // An arrow that went stopped on something: the remote Link's own collider reaches past the body capsule at
        // his head and shoulders, where it bursts or sticks, so its last step reaches further.
        int peer = pvp_target(item->hit_from, end, pos ? 0.1f : 0.4f, item->hit_peers, at);
        if (peer >= 0) {
            item->hit_peers |= 1u << peer;
            // An arrow does its bow's attack. An Ancient Arrow adds its own; a Bomb Arrow's blast is its damage.
            const SwmpGearModel *model = swmp_romfs_gear_model(item->pose.model);
            unsigned damage = item->arrow == SWMP_ARROW_BOMB ? 0 :
                (pvp.bow_attack ? pvp.bow_attack : 1) + (item->arrow == SWMP_ARROW_ANCIENT && model ? model->attack : 0);
            send_pvp_hit(cpu, (uint8_t)peer, arrow_element(item->arrow), SWMP_PVP_SOURCE_ARROW, damage, at, now);
        }
    }
    for (unsigned axis = 0; axis < 3; axis++) {
        item->step[axis] = pos ? end[axis] - item->hit_from[axis] : 0;
        item->hit_from[axis] = end[axis];
    }
}

// While the weapon's native trail plays, the hand sweeps the blade through what it hits. A new clip instance is a
// new swing of a combo. The Flame-, Frost- and Thunderblades (and their large and spear forms) carry their element.
static void test_swing_hits(Cpu *cpu, uint64_t player, const SwmpPlayerSnapshot *local, const SwmpGearSet *gear,
                            uint64_t now) {
    uint64_t heap_size = kernel_heap_size();
    SwmpGearFamily family = swmp_gear_family(gear->id[SWMP_GEAR_WEAPON]);
    const float *bone = local->weapon_blur && local->weapon_in_hand && pvp_reach[family] > 0 ?
        bone_matrix(player, heap_size, WEAPON_R_BONE, "Weapon_R") : NULL;
    if (!bone) {
        pvp.swinging = false;
        return;
    }
    float hand[3] = {bone[12], bone[13], bone[14]};
    if (!pvp.swinging || pvp.swing_activation != local->animation_activation) {
        pvp.swing_hits = 0;
        pvp.swing_activation = local->animation_activation;
        memcpy(pvp.hand, hand, sizeof pvp.hand);
    }
    pvp.swinging = true;
    float link[3];
    for (unsigned axis = 0; axis < 3; axis++) link[axis] = local->position_mm[axis] / 1000.0f;
    float reach = pvp_reach[family], at[3];
    uint8_t skip = pvp.swing_hits;
    int peer;
    while ((peer = pvp_target(pvp.hand, hand, reach, skip, at)) >= 0) {
        skip |= 1u << peer;
        // The blade reaches from the hand: not a player beyond it from Link.
        const float *feet = slots[peer].applied.position;
        float dx = feet[0] - link[0], dz = feet[2] - link[2];
        if (dx * dx + dz * dz > (reach + 1.2f) * (reach + 1.2f)) continue;
        pvp.swing_hits |= 1u << peer;
        const SwmpGearModel *model = swmp_romfs_gear_model(gear->id[SWMP_GEAR_WEAPON]);
        send_pvp_hit(cpu, (uint8_t)peer, swmp_blade_element(gear->id[SWMP_GEAR_WEAPON]), SWMP_PVP_SOURCE_MELEE,
                     model && model->attack ? model->attack : 1, at, now);
    }
    memcpy(pvp.hand, hand, sizeof pvp.hand);
}

typedef struct {
    float hand[3], link[3];
    uint64_t now, heap_size;
} RodScan;

static void scan_rod_bullet(uint64_t actor, const char *name, void *context) {
    RodScan *scan = context;
    SwmpPvpElement element = swmp_rod_bullet_element(name);
    if (!element || LD8(actor + 0x64) != 1) return;
    float pos[3];
    actor_position(actor, pos);
    if (distance_sq3(pos, scan->hand) > pvp_rod_spawn_m * pvp_rod_spawn_m) return;
    ItemRef ref = item_ref(actor, scan->heap_size);
    if (!ref.unit) return;
    unsigned free_slot = PVP_BULLETS;
    for (unsigned i = 0; i < PVP_BULLETS; i++) {
        if (same_item(pvp.bullets[i].ref, ref) || same_item(pvp.rejected[i], ref)) return;
        if (!pvp.bullets[i].ref.unit && free_slot == PVP_BULLETS) free_slot = i;
    }
    if (free_slot == PVP_BULLETS) return;
    pvp.bullets[free_slot].ref = ref;
    pvp.bullets[free_slot].element = element;
    pvp.bullets[free_slot].hit_peers = 0;
    pvp.bullets[free_slot].confirmed = false;
    pvp.bullets[free_slot].seen_at = scan->now;
    memcpy(pvp.bullets[free_slot].from, pos, sizeof pos);
    memcpy(pvp.bullets[free_slot].link, scan->link, sizeof scan->link);
}

// A magic rod's swing fires its elemental bullets (two more for the Lv2 rods). Link's are the ones that appear at his
// weapon hand while he holds a rod and fly away from him; each one is followed until it goes, and bursts there.
static void test_rod_hits(Cpu *cpu, uint64_t player, const SwmpPlayerSnapshot *local, const SwmpGearSet *gear,
                          uint64_t now) {
    uint64_t heap_size = kernel_heap_size();
    uint16_t weapon = gear->id[SWMP_GEAR_WEAPON];
    const float *bone = swmp_magic_rod(weapon) && local->weapon_in_hand ?
        bone_matrix(player, heap_size, WEAPON_R_BONE, "Weapon_R") : NULL;
    if (bone) {
        RodScan scan = {.hand = {bone[12], bone[13], bone[14]}, .now = now, .heap_size = heap_size};
        for (unsigned axis = 0; axis < 3; axis++) scan.link[axis] = local->position_mm[axis] / 1000.0f;
        each_actor(player, heap_size, scan_rod_bullet, &scan);
    }
    Cpu scratch = *cpu;
    scratch.sp -= SLOT_SIZE;
    const SwmpGearModel *rod = swmp_magic_rod(weapon) ? swmp_romfs_gear_model(weapon) : NULL;
    for (unsigned i = 0; i < PVP_BULLETS; i++) {
        if (!pvp.bullets[i].ref.unit) continue;
        bool expired = now - pvp.bullets[i].seen_at >= pvp_rod_life_ns;
        uint64_t actor = expired ? 0 : resolve_item(&scratch, scratch.sp, pvp.bullets[i].ref);
        float pos[3], at[3];
        if (actor) {
            actor_position(actor, pos);
        } else {
            // It burst on something: it may have hit within the step after its last sample.
            pvp.bullets[i].ref = (ItemRef){0};
            for (unsigned axis = 0; axis < 3; axis++) pos[axis] = pvp.bullets[i].from[axis] + pvp.bullets[i].step[axis];
        }
        if (!pvp.bullets[i].confirmed) {
            // Link's bullet leaves his rod away from him. One that goes before it moved, or comes his way, is not his.
            float away = 0, moved = 0;
            for (unsigned axis = 0; axis < 3; axis += 2) {
                float step = pos[axis] - pvp.bullets[i].from[axis];
                away += step * (pvp.bullets[i].from[axis] - pvp.bullets[i].link[axis]);
                moved += step * step;
            }
            if (actor && moved < 1e-4f) continue;  // not moving yet
            if (!actor || away <= 0) {
                if (actor) {
                    pvp.rejected[pvp.next_rejected++ % PVP_BULLETS] = pvp.bullets[i].ref;
                    LOG("[multiplayer] pvp: a rod bullet came at Link, not his\n");
                }
                pvp.bullets[i].ref = (ItemRef){0};
                continue;
            }
            pvp.bullets[i].confirmed = true;
        }
        int peer = pvp_target(pvp.bullets[i].from, pos, 0.4f, pvp.bullets[i].hit_peers, at);
        if (peer >= 0) {
            pvp.bullets[i].hit_peers |= 1u << peer;
            send_pvp_hit(cpu, (uint8_t)peer, pvp.bullets[i].element, SWMP_PVP_SOURCE_ROD,
                         rod && rod->attack ? rod->attack : 1, at, now);
        }
        // A bullet that went burst where it went. One that flew its whole life without bursting is just dropped.
        if (!actor && !expired) send_pvp_splash(cpu, pvp.bullets[i].element, pos, pvp.bullets[i].hit_peers, now);
        for (unsigned axis = 0; axis < 3; axis++) {
            pvp.bullets[i].step[axis] = pos[axis] - pvp.bullets[i].from[axis];
            pvp.bullets[i].from[axis] = pos[axis];
        }
    }
}

static const char *pvp_element_name(uint8_t element) {
    static const char *const names[SWMP_PVP_ELEMENT_COUNT] = {"", " fire", " ice", " shock", " blast"};
    return element < SWMP_PVP_ELEMENT_COUNT ? names[element] : "";
}

static const char *pvp_source_name(uint8_t source) {
    static const char *const names[SWMP_PVP_SOURCE_COUNT] = {"swing", "arrow", "rod", "splash"};
    return source < SWMP_PVP_SOURCE_COUNT ? names[source] : "?";
}

static void show_pvp_element(Cpu *cpu, uint8_t peer, uint8_t element, uint64_t now);
static void show_pvp_spark(Cpu *cpu, uint8_t peer, const float at[3]);

static void send_pvp_hit(Cpu *cpu, uint8_t target, SwmpPvpElement element, SwmpPvpSource source, unsigned damage,
                         const float at[3], uint64_t now) {
    if (now - pvp.last_hit[target] < pvp_hit_gap_ns) return;
    if (damage > SWMP_PVP_DAMAGE_MAX) damage = SWMP_PVP_DAMAGE_MAX;
    SwmpPlayerHit hit = {.target = target, .element = element, .source = source, .damage = (uint16_t)damage};
    for (unsigned axis = 0; axis < 3; axis++) hit.position_mm[axis] = (int32_t)lroundf(at[axis] * 1000);
    if (!swmp_m1_send_player_hit(lobby_generation, &hit)) return;
    pvp.last_hit[target] = now;
    // The host sends the hit on to the other clients; this game shows its element itself. A splash's burst already
    // plays here, and it may not catch the target.
    if (source != SWMP_PVP_SOURCE_SPLASH) {
        show_pvp_element(cpu, target, element, now);
        // The attacker's feedback: a spark where it landed, and a swing's hit stop.
        show_pvp_spark(cpu, target, at);
        if (source == SWMP_PVP_SOURCE_MELEE) framepace_hit_stop(pvp_hit_stop_ns);
    }
    LOG("[multiplayer] pvp: %s hit peer %u for %u%s at %.1f, %.1f, %.1f\n", pvp_source_name(source), target, damage,
        pvp_element_name(element), at[0], at[1], at[2]);
}

// The burst an elemental Chuchu leaves burns, freezes or shocks Link where it appears, as natively. A Bomb Arrow's
// hit is the Explode bullet. The game removes each once it has played.
static void request_pvp_burst(Cpu *cpu, uint64_t context, const char *actor, const float at[3], uint64_t now) {
    if (!pvp.burst_storage) pvp.burst_storage = actor_slots_alloc();
    for (unsigned i = 0; pvp.burst_storage && i < PVP_BURSTS; i++) {
        if (pvp.bursts[i].requested) continue;
        Pose pose = {0};
        memcpy(pose.position, at, sizeof pose.position);
        bool requested = request_actor(cpu, pvp.burst_storage + i * SLOT_SIZE, context, &pose, actor, 0);
        if (requested) pvp.bursts[i] = (Explosion){.requested = true, .deadline = now + request_ns};
        LOG("[multiplayer] pvp: %s at %.1f, %.1f, %.1f%s\n", actor, at[0], at[1], at[2], requested ? "" : " rejected");
        return;
    }
}

static void update_pvp_bursts(Cpu *cpu, uint64_t now) {
    for (unsigned i = 0; pvp.burst_storage && i < PVP_BURSTS; i++) {
        Explosion *burst = &pvp.bursts[i];
        if (!burst->requested) continue;
        uint64_t addr = pvp.burst_storage + i * SLOT_SIZE;
        if (call(cpu, g_site.mp_presence_ready, addr, 0, 0) & 1) {
            if (retain_actor(cpu, addr)) call(cpu, g_site.actor_index_release, addr + INDEX_OFFSET, 0, 0);
            call(cpu, g_site.mp_presence_release, addr, 0, 0);
            *burst = (Explosion){0};
        } else if (now >= burst->deadline || (call(cpu, g_site.mp_presence_failed, addr, 0, 0) & 1)) {
            LOG("[multiplayer] pvp: burst %u failed\n", i);
            release_actor(cpu, addr, false);
            *burst = (Explosion){0};
        }
    }
}

// Link's damage component (actor +0x840) adds a hit through its own vtable +0x178 (1.9.0 0x7000cc4fbc), as the
// native damage update does each frame, and Link's damage handling takes the life and plays the reaction in the same
// frame. Kind 7 with reaction 6 at priority 2 is the native flinch of a melee hit; a lethal hit is his native death.
static bool damage_link(Cpu *source, uint64_t player, unsigned damage) {
    uint64_t heap_size = kernel_heap_size();
    if (strcmp(g_game_version, "1.9.0") || !heap_object(player, heap_size, 0x848)) return false;
    uint64_t component = LD64(player + 0x840);
    if (!heap_object(component, heap_size, 0x90) || LD64(component + 0x18) != player) return false;
    uint64_t vtable = LD64(component);
    if (!guest_range(vtable, 0x180) || LD64(vtable + 0x178) != UINT64_C(0x7000cc4fbc)) return false;
    Cpu cpu = *source;
    cpu.x[0] = component;
    cpu.x[1] = 7;
    cpu.x[2] = damage;
    cpu.x[3] = cpu.x[4] = 0;
    cpu.x[5] = 6;
    cpu.x[6] = 2;
    cpu.x[7] = 1;
    guest_call(&cpu, LD64(vtable + 0x178));
    return (cpu.x[0] & 1) != 0;
}

// Link's armor takes its defense off the weapon's damage, a quarter heart at least, as natively. (Food's defense and
// set bonuses are not counted.) An element's burst is the native one and goes through his own defense.
static void apply_pvp_damage(Cpu *cpu, uint64_t player, const SwmpPlayerHit *hit) {
    unsigned defense = 0;
    for (unsigned part = 0; part < SWMP_ARMOR_SLOTS; part++) defense += local_armor.defense[part];
    unsigned damage = hit->damage > defense ? hit->damage - defense : 1;
    bool damaged = damage_link(cpu, player, damage);
    LOG("[multiplayer] pvp: peer %u's %s hit Link for %u (%u, defense %u)%s%s\n", hit->attacker,
        pvp_source_name(hit->source), damage, hit->damage, defense, pvp_element_name(hit->element),
        damaged ? "" : " (not taken)");
}

// The element's burst, if any. Returns whether the damage waits for it.
static bool apply_pvp_element(Cpu *cpu, uint64_t context, const SwmpPlayerSnapshot *local, const SwmpPlayerHit *hit,
                              uint64_t now) {
    static const char *const bursts[SWMP_PVP_ELEMENT_COUNT] = {
        [SWMP_PVP_ELEMENT_FIRE] = "ExpandFireField", [SWMP_PVP_ELEMENT_ICE] = "ExpandIceField",
        [SWMP_PVP_ELEMENT_SHOCK] = "ExpandElectricField", [SWMP_PVP_ELEMENT_BLAST] = "Explode",
    };
    const char *burst = hit->element < SWMP_PVP_ELEMENT_COUNT ? bursts[hit->element] : NULL;
    float at[3];
    for (unsigned axis = 0; axis < 3; axis++) {
        // An element bursts on Link, a blast or a splash where the burst was.
        bool there = hit->element == SWMP_PVP_ELEMENT_BLAST || hit->source == SWMP_PVP_SOURCE_SPLASH;
        at[axis] = (there ? hit->position_mm[axis] : local->position_mm[axis]) / 1000.0f;
    }
    if (hit->element != SWMP_PVP_ELEMENT_BLAST) at[1] += hit->source == SWMP_PVP_SOURCE_SPLASH ? 0.3f : 0.5f;
    if (!burst || !valid_position(at)) return false;
    request_pvp_burst(cpu, context, burst, at, now);
    LOG("[multiplayer] pvp: peer %u's %s hit Link with%s\n", hit->attacker, pvp_source_name(hit->source),
        pvp_element_name(hit->element));
    return true;
}

// The other peers show a hit's element on the target's remote Link with Link's own effects: he burns and is shocked
// for a while, and the ice bursts on him (Link's native frozen block is not an effect).
static void show_pvp_element(Cpu *cpu, uint8_t peer, uint8_t element, uint64_t now) {
    static const char *const keys[SWMP_PVP_ELEMENT_COUNT] = {
        [SWMP_PVP_ELEMENT_FIRE] = "Chemical_Fire", [SWMP_PVP_ELEMENT_ICE] = "Chemical_IceMagic",
        [SWMP_PVP_ELEMENT_SHOCK] = "ElectricShock",
    };
    const char *key = element < SWMP_PVP_ELEMENT_COUNT ? keys[element] : NULL;
    Placeholder *slot = &slots[peer];
    if (!key || !storage || !slot->generation || !slot->visible || !slot->proxy) return;
    uint64_t addr = storage + peer * SLOT_SIZE, actor = resolve(cpu, addr);
    if (actor && element == SWMP_PVP_ELEMENT_ICE) {
        float chest[3];
        memcpy(chest, slot->applied.position, sizeof chest);
        chest[1] += 1.0f;
        place_effect(cpu, actor, key, chest, false);
    }
    // Then his ELink's Frozen, the glints of a frozen Link, held like the fire. (His white frozen body is a material
    // change, not an effect.)
    if (actor && element == SWMP_PVP_ELEMENT_ICE) key = "Frozen";
    if (actor) {
        if (pvp.shown[peer].generation != slot->generation) pvp.shown[peer].effect = (EffectHandle){0};
        update_effect(cpu, actor, &pvp.shown[peer].effect, key);
        LOG("[multiplayer] pvp: %s on peer %u's remote Link%s\n", key, peer, pvp.shown[peer].effect.event ? "" : " (none)");
        pvp.shown[peer].generation = slot->generation;
        pvp.shown[peer].until = now + pvp_effect_ns;
    }
    call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
}

// The spark the attacker sees where a hit landed on a remote Link. His ELink user (Player_GameRom) has no hit
// effect of its own; Chemical_Flint is the flint's burst of sparks at the spot. (Chemical_Spark's sparks fly high
// above it, and GuardJustHit, the perfect guard's, flashes the whole screen.)
static void show_pvp_spark(Cpu *cpu, uint8_t peer, const float at[3]) {
    Placeholder *slot = &slots[peer];
    if (!storage || !slot->generation || !slot->visible || !slot->proxy || !valid_position(at)) return;
    uint64_t addr = storage + peer * SLOT_SIZE, actor = resolve(cpu, addr);
    if (actor) place_effect(cpu, actor, "Chemical_Flint", at, false);
    call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
}

static void fade_pvp_elements(Cpu *cpu, uint64_t now) {
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        if (!pvp.shown[peer].effect.event) continue;
        Placeholder *slot = &slots[peer];
        // A retired remote Link took its effect with it.
        if (!storage || slot->generation != pvp.shown[peer].generation || !slot->visible) {
            memset(&pvp.shown[peer], 0, sizeof pvp.shown[peer]);
            continue;
        }
        if (now < pvp.shown[peer].until) continue;
        uint64_t addr = storage + peer * SLOT_SIZE, actor = resolve(cpu, addr);
        if (actor) update_effect(cpu, actor, &pvp.shown[peer].effect, NULL);
        call(cpu, g_site.actor_link_release, addr + LINK_OFFSET, 0, 0);
        memset(&pvp.shown[peer], 0, sizeof pvp.shown[peer]);
    }
}

static void update_pvp(Cpu *cpu, uint64_t player, uint64_t context, const SwmpM1Roster *roster,
                       const SwmpPlayerSnapshot *local, const SwmpGearSet *gear, uint64_t now) {
    update_pvp_bursts(cpu, now);
    fade_pvp_elements(cpu, now);
    SwmpPlayerHit hits[SWMP_PLAYER_HIT_QUEUE];
    unsigned count = swmp_m1_take_player_hits(roster->lobby_generation, hits);
    for (unsigned i = 0; i < count && pvp_on; i++) {
        if (hits[i].target != roster->local_peer) {
            if (hits[i].source != SWMP_PVP_SOURCE_SPLASH) show_pvp_element(cpu, hits[i].target, hits[i].element, now);
            continue;
        }
        unsigned free_slot = 0;
        for (unsigned j = 1; j < PVP_PENDING; j++)
            if (pvp.pending[j].at < pvp.pending[free_slot].at) free_slot = j;
        pvp.pending[free_slot].hit = hits[i];
        pvp.pending[free_slot].at = now;
        pvp.pending[free_slot].damage_at = 0;
    }
    if (!pvp_on || !player || !context) {
        memset(pvp.pending, 0, sizeof pvp.pending);
        memset(pvp.bullets, 0, sizeof pvp.bullets);
        pvp.swinging = false;
        return;
    }
    const SwmpGearModel *bow = swmp_romfs_gear_model(gear->id[SWMP_GEAR_BOW]);
    if (bow && bow->attack) pvp.bow_attack = bow->attack;
    // A paused game or an event holds the hits until Link can take them. A dead Link takes none.
    bool ready = !framepace_paused() && !framepace_in_event() && local->health_q4 && !(local->flags & SWMP_PLAYER_DEAD);
    for (unsigned i = 0; i < PVP_PENDING; i++) {
        if (!pvp.pending[i].at) continue;
        if (now - pvp.pending[i].at >= pvp_pending_ns || (local->flags & SWMP_PLAYER_DEAD)) {
            pvp.pending[i].at = 0;
        } else if (ready && !pvp.pending[i].damage_at) {
            const SwmpPlayerHit *hit = &pvp.pending[i].hit;
            if (apply_pvp_element(cpu, context, local, hit, now) && hit->damage) {
                pvp.pending[i].damage_at = now + pvp_element_damage_ns;
                pvp.pending[i].at = now;  // it waits from here
            } else {
                if (hit->damage) apply_pvp_damage(cpu, player, hit);
                pvp.pending[i].at = 0;
            }
        } else if (ready && now >= pvp.pending[i].damage_at) {
            apply_pvp_damage(cpu, player, &pvp.pending[i].hit);
            pvp.pending[i].at = pvp.pending[i].damage_at = 0;
        }
    }
    if (framepace_paused() || (local->flags & SWMP_PLAYER_DEAD)) return;
    test_swing_hits(cpu, player, local, gear, now);
    test_rod_hits(cpu, player, local, gear, now);
}

void rt_mp_presence_tick(Cpu *cpu) {
#ifdef SW_MULTIPLAYER
    SwmpM1Roster roster = swmp_m1_roster();
    if (!roster.lobby_generation && !storage) return;
    if (!g_site.mp_presence_create || !g_site.mp_presence_move || !g_site.actor_index_assign ||
        (cpu->sp & 15) || !guest_range(cpu->sp - 0x80, 0xe0)) return;

    uint64_t now = plat_now_ns(), now_ms = now / UINT64_C(1000000);
    // The skinning hook moves a held weapon only onto a hand from the same frame.
    atomic_fetch_add(&palette_frame, 1);
    uint64_t player = 0;
    SwmpGearSet gear = {0};
    ItemRef equipped[SWMP_GEAR_SLOTS] = {0};
    bool changed = lobby_generation != roster.lobby_generation;
    if (changed) {
        local_motion_at = local_slope_at = 0;
        local_bow_pitch = 0;
        local_jumping = false;
        local_traversal.action = SWMP_PROXY_IDLE;
        local_throw = (ThrowState){0};
        local_horse_attack = SWMP_PROXY_IDLE;
        local_pouch_at = 0;
        local_armor_at = 0;
        memset(&local_armor, 0, sizeof local_armor);
    }
    SwmpPlayerSnapshot local = roster.lobby_generation ?
        sample_player(cpu, now, &player, &gear, equipped) : (SwmpPlayerSnapshot){0};
    uint64_t context = local.area_id ? spawn_context() : 0;
    if (!context) {
        local = (SwmpPlayerSnapshot){0};
        player = 0;
        local_jumping = false;
        local_bow_pitch = 0;
        local_traversal.action = SWMP_PROXY_IDLE;
        local_throw = (ThrowState){0};
        local_horse_attack = SWMP_PROXY_IDLE;
        local_pouch_at = 0;
        memset(equipped, 0, sizeof equipped);
    }
    bool world_changed = local_context != context || local_actor != player || local_area != local.area_id;
    pvp_on = roster.lobby_generation && roster.pvp;
    update_enemies(cpu, player, equipped, &roster, &local, now, world_changed || changed);
    if (g_site.mp_material_manager)
        sample_items(cpu, player, equipped, world_changed || changed, now, &local);
    if (!world_changed && !changed) {
        sample_bomb_claims(cpu, player, &local);
        sample_ice_claims(&local, now);
    }
    update_pickups(cpu, player, &roster, &local, now_ms, world_changed || changed);
    SwmpEnvironment environment;
    bool sampled_environment = update_environment(cpu, &roster, local.area_id, now_ms, &environment);
    swmp_m1_publish_state(roster.lobby_generation, &local, gear, sampled_environment ? &environment : NULL, now_ms);
    if ((world_changed || changed) && roster.lobby_generation)
        LOG("[multiplayer] local area %u %s\n", local.area_id, context ? "ready" : "unavailable");
    if (world_changed) local_motion_at = local_slope_at = 0;
    local_context = context;
    local_actor = player;
    local_area = local.area_id;
    lobby_generation = roster.lobby_generation;
    if (!storage) {
        bool any = false;
        for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) any |= roster.remotes.generation[peer] != 0;
        if (!any || !context) return;
        storage = actor_slots_alloc();
        if (!storage) return;
    }

    SwmpNameAnchor anchors[SWMP_MAX_PEERS] = {0};
    for (uint8_t peer = 0; peer < SWMP_MAX_PEERS; peer++) {
        Placeholder *slot = &slots[peer];
        const SwmpPosition *position = &roster.positions[peer];
        Pose pose = snapshot_pose(&position->snapshot);
        uint64_t generation = roster.remotes.generation[peer];
        bool has_pose = context && generation && position->snapshot.area_id == local.area_id &&
            position->snapshot.phase_id == local.phase_id &&
            swmp_position_fresh(position, now_ms) && valid_position(pose.position);
        RemotePlayback *track = &playback[peer];
        bool reset_playback = changed || world_changed || track->generation != generation;
        // A scene load withdraws the source pose immediately. Finish the departure
        // samples already buffered at the origin before retiring its proxy.
        bool departing = false;
        if (!has_pose && !reset_playback && slot->visible && track->count) {
            const PlaybackSample *last = &track->samples[track->count - 1];
            departing = (last->snapshot.action == SWMP_PROXY_WARP_DEPART ||
                         last->snapshot.action == SWMP_PROXY_SHRINE_EXIT) &&
                now_ms < last->play_at + SWMP_POSITION_INTERVAL_MS;
        }
        reset_playback |= !has_pose && !departing;
        if (reset_playback) {
            uint64_t item_context = !has_pose && !changed && !world_changed && track->generation == generation ?
                context : 0;
            track->generation = generation;
            track->count = 0;
            update_items(cpu, peer, now, item_context, &local, NULL, NULL);
        }
        float distance_sq = has_pose ? distance_squared(&local, &pose) : INFINITY;
        SwmpPlayerSnapshot sample = {0};
        bool interpolating = false, phase_interpolating = false;
        if (has_pose || departing) {
            if (has_pose) queue_playback(track, position, now_ms);
            sample = sample_playback(track, now_ms, &pose, &interpolating, &phase_interpolating);
            update_items(cpu, peer, now, context, &local, &sample, &pose);
            if (context && player) {
                follow_bomb_claims(cpu, &sample, &pose, roster.local_peer, now);
                follow_ice_claims(cpu, &sample, roster.local_peer, peer);
            }
            if (departing) distance_sq = distance_squared(&local, &pose);
        }
        float radius = slot->generation == generation ? retain_radius : spawn_radius;
        bool desired = context && distance_sq <= radius * radius;
        if (!desired || slot->generation) creation_deferred_at[peer] = 0;
        if (slot->generation && (changed || world_changed || slot->generation != generation || !desired)) {
            const char *reason = changed || slot->generation != generation ? "roster changed" :
                !context ? "local world unavailable" : world_changed ? "local world changed" :
                !has_pose ? "remote position unavailable" : "out of range";
            retire(cpu, peer, now, reason);
        } else if (slot->generation) {
            poll_actor(cpu, peer, now, &pose, &sample, phase_interpolating, &local, &anchors[peer]);
            update_gear(cpu, peer, now, context, &sample, &roster.equipment[peer], pose.action, interpolating);
        } else if (desired && now >= slot->deadline) {
            // A local event or the pause menu stops actors before their first animation update, so a
            // proxy created then stands in its bind pose (a T-pose) until the world runs again. Some events
            // wait for input, so the wait is bounded.
            if (framepace_in_event() || framepace_paused()) {
                if (!creation_deferred_at[peer]) creation_deferred_at[peer] = now;
                if (now - creation_deferred_at[peer] < creation_defer_ns) continue;
            }
            creation_deferred_at[peer] = 0;
            uint64_t addr = storage + peer * SLOT_SIZE;
            bool proxy = swmp_romfs_proxy_ready();
            if (!proxy && local.area_id != GAME_PLACE_MAIN_FIELD_AREA) continue;
            if (!proxy) pose.pitch = pose.yaw = pose.roll = 0;
            if (request_actor(cpu, addr, context, &pose, proxy ? SWMP_PROXY_ACTOR : placeholder_name, 0)) {
                *slot = (Placeholder){.generation = generation, .deadline = now + request_ns, .proxy = proxy,
                    .applied = pose, .animation = SWMP_PROXY_ACTION_COUNT};
            } else {
                retire(cpu, peer, now, "creation rejected");
            }
        }
    }
    swmp_m1_publish_name_anchors(roster.lobby_generation, anchors);
    update_horses(cpu, player, context, &roster, &local, now, changed || world_changed);
    update_pvp(cpu, player, context, &roster, &local, &gear, now);
    update_level(&roster);
#else
    (void)cpu;
#endif
}
