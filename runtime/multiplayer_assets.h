#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocol.h"

#define SWMP_ARMOR_ACTOR_PREFIX "SwmpArmor"
#define SWMP_PROXY_ACTOR "SwmpRemoteLinkProxy"
#define SWMP_PROXY_PACK "Actor/Pack/" SWMP_PROXY_ACTOR ".sbactorpack"
#define SWMP_PROXY_TEMPLATE "Actor/Pack/Obj_RockGray_A_M_01.sbactorpack"
#define SWMP_PROXY_TARGET_TEMPLATE "Actor/Pack/Enemy_Bokoblin_Junior.sbactorpack"
#define SWMP_PROXY_ARROW_HEIGHT 0.55f  // Cursor offset from Link's Head bone.
#define SWMP_ACTOR_INFO "Actor/ActorInfo.product.sbyml"
#define SWMP_PLAYER_ANIMATION "Player_Animation"
#define SWMP_PROXY_ANIMATION "SwmpLinkAnimation"
#define SWMP_PLAYER_ANIMATION_FILE "Model/" SWMP_PLAYER_ANIMATION ".sbfres"
#define SWMP_PROXY_ANIMATION_FILE "Model/" SWMP_PROXY_ANIMATION ".sbfres"
#define SWMP_SHRINE_EXIT_ANIMATION "SwmpShrineExit"
#define SWMP_SHRINE_EXIT_ANIMATION_FILE "Model/" SWMP_SHRINE_EXIT_ANIMATION ".sbfres"
#define SWMP_CAMP_ANIMATION "SwmpCampfire"
#define SWMP_CAMP_ANIMATION_FILE "Model/" SWMP_CAMP_ANIMATION ".sbfres"
#define SWMP_STOCK_HORSE_ANIMATION "Model/Horse_Link_Animation.sbfres"
#define SWMP_PROXY_HORSE_ANIMATION "SwmpHorseAnimation"
#define SWMP_PROXY_HORSE_ANIMATION_FILE "Model/" SWMP_PROXY_HORSE_ANIMATION ".sbfres"

typedef struct {
    SwmpGearSlot slot;
    const char *model, *actor, *label;
    const char *template_pack, *bundle, *pack, *actor_link, *model_user, *model_list;
} SwmpGearAsset;

enum {
    SWMP_PARAGLIDER_ASSET = 1,
    SWMP_ARROW_ASSET_BASE = SWMP_PARAGLIDER_ASSET,
    SWMP_HORSE_ASSET = SWMP_ARROW_ASSET_BASE + SWMP_ARROW_COUNT,
    SWMP_RUNE_ASSET,
    SWMP_VISUAL_ASSET_COUNT,
    SWMP_PARAGLIDER_SLOT = SWMP_GEAR_SLOTS,
    SWMP_NOCKED_ARROW_SLOT,
    SWMP_HORSE_SLOT,
    SWMP_RUNE_SLOT,
    SWMP_FIRST_ARMOR_SLOT,
    SWMP_VISUAL_SLOTS = SWMP_FIRST_ARMOR_SLOT + SWMP_ARMOR_SLOTS,
};

enum { SWMP_MAX_GEAR_MODELS = 640 };

typedef struct {
    uint32_t id;
    char name[48], actor[24], folder[48], model[48];
    char elink[48];  // a melee weapon's native ELink user, which holds its swing trail, or an arrow's
    uint16_t attack;  // ActorInfo attackPower: a weapon's or bow's attack, a Bomb or Ancient Arrow's own
    bool ready, animated;
} SwmpGearModel;

typedef struct {
    SwmpGearModel models[SWMP_MAX_GEAR_MODELS];
    unsigned count;
} SwmpGearCatalog;

enum { SWMP_MAX_ARMOR_MODELS = 160, SWMP_MAX_ARMOR_NAMES = 512 };

typedef struct {
    uint32_t id;
    SwmpArmorSlot slot;
    uint32_t heap_size;
    char actor[24], folder[32], model[48];
    char native[48];  // the first native armor actor with this model, for its cloth physics
    bool ready, cloth;
} SwmpArmorAsset;

typedef struct {
    SwmpArmorAsset models[SWMP_MAX_ARMOR_MODELS];
    // defense: ActorInfo armorDefenceAddLevel, the piece's defense at its star level (Hylian Hood: 3, 5, 8, 12, 20)
    struct { uint32_t native_id, model_id; SwmpArmorSlot slot; uint16_t defense; } names[SWMP_MAX_ARMOR_NAMES];
    uint32_t defaults[SWMP_ARMOR_SLOTS];
    unsigned model_count, name_count;
} SwmpArmorCatalog;

extern const SwmpGearAsset swmp_gear_assets[SWMP_VISUAL_ASSET_COUNT];

// Stable values carried in the player snapshot's action field.
typedef enum {
    SWMP_PROXY_IDLE,
    SWMP_PROXY_JUMP,
    SWMP_PROXY_WALK,
    SWMP_PROXY_DASH,
    SWMP_PROXY_RUN,
    SWMP_PROXY_LAND,
    SWMP_PROXY_AXE_DRAW,
    SWMP_PROXY_AXE_SWING,
    SWMP_PROXY_AXE_FINISH,
    SWMP_PROXY_AXE_SPIN,
    SWMP_PROXY_AXE_READY,
    SWMP_PROXY_AXE_STOW,
    SWMP_PROXY_CROUCH_IDLE,
    SWMP_PROXY_CROUCH_MOVE,
    SWMP_PROXY_SHIELD_GUARD,
    SWMP_PROXY_BOW_RELOAD,
    SWMP_PROXY_BOW_AIM,
    SWMP_PROXY_BOW_SHOOT,
    SWMP_PROXY_SWIM_WAIT,
    SWMP_PROXY_SWIM_MOVE,
    SWMP_PROXY_SWIM_DASH,
    SWMP_PROXY_CLIMB_WAIT,
    SWMP_PROXY_CLIMB_MOVE,
    SWMP_PROXY_CLIMB_JUMP,
    SWMP_PROXY_CLIMB_RIGHT,
    SWMP_PROXY_CLIMB_UP_RIGHT,
    SWMP_PROXY_CLIMB_UP_LEFT,
    SWMP_PROXY_CLIMB_LEFT,
    SWMP_PROXY_CLIMB_DOWN_LEFT,
    SWMP_PROXY_CLIMB_DOWN,
    SWMP_PROXY_CLIMB_DOWN_RIGHT,
    SWMP_PROXY_CLIMB_ENTER,
    SWMP_PROXY_CLIMB_MANTLE,
    SWMP_PROXY_GLIDE_DEPLOY,
    SWMP_PROXY_GLIDE,
    SWMP_PROXY_FALL,
    SWMP_PROXY_CLIMB_JUMP_RIGHT,
    SWMP_PROXY_CLIMB_JUMP_UP_RIGHT,
    SWMP_PROXY_CLIMB_JUMP_UP_LEFT,
    SWMP_PROXY_CLIMB_JUMP_LEFT,
    SWMP_PROXY_SWIM_FAST,
    SWMP_PROXY_SWIM_SLOW_LEFT,
    SWMP_PROXY_SWIM_SLOW_RIGHT,
    SWMP_PROXY_SWIM_FAST_LEFT,
    SWMP_PROXY_SWIM_FAST_RIGHT,
    SWMP_PROXY_SWIM_LOCK_FORWARD,
    SWMP_PROXY_SWIM_LOCK_BACK,
    SWMP_PROXY_SWIM_LOCK_LEFT,
    SWMP_PROXY_SWIM_LOCK_RIGHT,
    SWMP_PROXY_SWORD_DRAW,
    SWMP_PROXY_SWORD_READY,
    SWMP_PROXY_SWORD_STOW,
    SWMP_PROXY_SWORD_SWING,
    SWMP_PROXY_SWORD_CHAIN_2,
    SWMP_PROXY_SWORD_CHAIN_3,
    SWMP_PROXY_SWORD_FINISH,
    SWMP_PROXY_SPEAR_DRAW,
    SWMP_PROXY_SPEAR_READY,
    SWMP_PROXY_SPEAR_STOW,
    SWMP_PROXY_SPEAR_THRUST,
    SWMP_PROXY_SPEAR_CHAIN_2,
    SWMP_PROXY_SPEAR_FINISH,
    SWMP_PROXY_SPEAR_CHAIN_3,
    SWMP_PROXY_SPEAR_CHAIN_4,
    SWMP_PROXY_AXE_CHARGE_READY,
    SWMP_PROXY_SWORD_CHARGE_READY,
    SWMP_PROXY_SWORD_CHARGE,
    SWMP_PROXY_SPEAR_CHARGE_READY,
    SWMP_PROXY_SPEAR_CHARGE,
    SWMP_PROXY_SPEAR_CHARGE_FINISH,
    SWMP_PROXY_SHIELD_PARRY,
    SWMP_PROXY_SHIELD_HIT,
    SWMP_PROXY_SHIELD_BREAK,
    SWMP_PROXY_BOW_DRAW,
    SWMP_PROXY_BOW_STOW,
    SWMP_PROXY_BOW_READY,
    SWMP_PROXY_STEP,
    SWMP_PROXY_STEP_LEFT,
    SWMP_PROXY_STEP_RIGHT,
    SWMP_PROXY_STEP_FORWARD,
    SWMP_PROXY_STEP_BACK,
    SWMP_PROXY_STEP_LAND,
    SWMP_PROXY_STEP_LAND_LEFT,
    SWMP_PROXY_STEP_LAND_RIGHT,
    SWMP_PROXY_STEP_LAND_FORWARD,
    SWMP_PROXY_STEP_LAND_BACK,
    SWMP_PROXY_BACK_JUMP,
    SWMP_PROXY_BACK_JUMP_LAND,
    SWMP_PROXY_DAMAGE_LIGHT,
    SWMP_PROXY_DAMAGE_MEDIUM,
    SWMP_PROXY_KNOCKDOWN,
    SWMP_PROXY_GET_UP,
    SWMP_PROXY_TUMBLE,
    SWMP_PROXY_TUMBLE_LAND,
    SWMP_PROXY_HARD_LAND,
    SWMP_PROXY_HARD_LAND_RECOVER,
    SWMP_PROXY_CLIMB_RELEASE,
    SWMP_PROXY_SHIELD_WALK_FORWARD,
    SWMP_PROXY_SHIELD_WALK_BACK,
    SWMP_PROXY_SHIELD_WALK_LEFT,
    SWMP_PROXY_SHIELD_WALK_RIGHT,
    SWMP_PROXY_SURF_MOUNT,
    SWMP_PROXY_SURF_MOUNT_GLIDE,
    SWMP_PROXY_SURF_RIDE,
    SWMP_PROXY_SURF_JUMP,
    SWMP_PROXY_SURF_AIR,
    SWMP_PROXY_SURF_LAND,
    SWMP_PROXY_SURF_DISMOUNT,
    SWMP_PROXY_SURF_STAGGER,
    SWMP_PROXY_SURF_FAILED,
    SWMP_PROXY_SHIELD_DRAW,
    SWMP_PROXY_SWORD_THROW_WINDUP,
    SWMP_PROXY_LSWORD_THROW_WINDUP,
    SWMP_PROXY_SPEAR_THROW_WINDUP,
    SWMP_PROXY_SWORD_THROW_AIM,
    SWMP_PROXY_LSWORD_THROW_AIM,
    SWMP_PROXY_SPEAR_THROW_AIM,
    SWMP_PROXY_SWORD_THROW_RELEASE,
    SWMP_PROXY_LSWORD_THROW_RELEASE,
    SWMP_PROXY_SPEAR_THROW_RELEASE,
    SWMP_PROXY_SWORD_THROW_CATCH,
    SWMP_PROXY_LSWORD_THROW_CATCH,
    SWMP_PROXY_HOLD_FEW,
    SWMP_PROXY_HOLD_MANY,
    SWMP_PROXY_PUT_MATERIALS,
    SWMP_PROXY_TOSS_MATERIALS,
    SWMP_PROXY_LIFT_PROP,
    SWMP_PROXY_HOLD_PROP,
    SWMP_PROXY_PUT_PROP,
    SWMP_PROXY_THROW_PROP,
    SWMP_PROXY_WALK_HOLD_FEW,
    SWMP_PROXY_WALK_HOLD_MANY,
    SWMP_PROXY_RUN_HOLD_FEW,
    SWMP_PROXY_RUN_HOLD_MANY,
    SWMP_PROXY_LADDER_READY,
    SWMP_PROXY_LADDER_WAIT,
    SWMP_PROXY_LADDER_UP,
    SWMP_PROXY_LADDER_UP_RIGHT,
    SWMP_PROXY_LADDER_UP_END,
    SWMP_PROXY_LADDER_DOWN_START,
    SWMP_PROXY_LADDER_DOWN,
    SWMP_PROXY_LADDER_DOWN_END,
    SWMP_PROXY_LADDER_JUMP,
    SWMP_PROXY_LADDER_LAND,
    SWMP_PROXY_POLE_MOUNT,
    SWMP_PROXY_POLE_HOLD,
    SWMP_PROXY_WARP_DEPART,
    SWMP_PROXY_WARP_ARRIVE,
    SWMP_PROXY_HORSE_WAIT,
    SWMP_PROXY_HORSE_WALK,
    SWMP_PROXY_HORSE_TROT,
    SWMP_PROXY_HORSE_CANTER,
    SWMP_PROXY_HORSE_GALLOP,
    SWMP_PROXY_HORSE_BACK,
    SWMP_PROXY_HORSE_JUMP,
    SWMP_PROXY_HORSE_REAR,
    SWMP_PROXY_HORSE_RODEO,
    SWMP_PROXY_HORSE_SWORD_RIGHT,
    SWMP_PROXY_HORSE_SWORD_LEFT,
    SWMP_PROXY_HORSE_LSWORD_RIGHT,
    SWMP_PROXY_HORSE_LSWORD_LEFT,
    SWMP_PROXY_HORSE_SPEAR_RIGHT,
    SWMP_PROXY_HORSE_SPEAR_LEFT,
    SWMP_PROXY_HORSE_SWORD_CHARGE,
    SWMP_PROXY_HORSE_LSWORD_CHARGE,
    SWMP_PROXY_HORSE_SPEAR_CHARGE,
    SWMP_PROXY_HORSE_BOW_LOAD,
    SWMP_PROXY_HORSE_BOW_AIM,
    SWMP_PROXY_HORSE_BOW_SHOOT,
    SWMP_PROXY_HORSE_BOW_BACK_LOAD,
    SWMP_PROXY_HORSE_BOW_BACK_AIM,
    SWMP_PROXY_HORSE_BOW_BACK_SHOOT,
    SWMP_PROXY_HORSE_BOW_END,
    SWMP_PROXY_WATER_DIVE,
    SWMP_PROXY_WATER_SURFACE,
    SWMP_PROXY_SWIM_JUMP,
    SWMP_PROXY_STAMINA_OUT_START,
    SWMP_PROXY_STAMINA_OUT_WAIT,
    SWMP_PROXY_STAMINA_OUT_END,
    SWMP_PROXY_WHISTLE,
    SWMP_PROXY_WHISTLE_CROUCH,
    SWMP_PROXY_WHISTLE_MOVE,
    SWMP_PROXY_CLIMB_SLIP,
    SWMP_PROXY_CLIMB_SLIP_FALL,
    SWMP_PROXY_SURF_ATTACK,
    SWMP_PROXY_SWORD_GUARD,
    SWMP_PROXY_SWORD_GUARD_WALK_FORWARD,
    SWMP_PROXY_SWORD_GUARD_WALK_BACK,
    SWMP_PROXY_SWORD_GUARD_WALK_LEFT,
    SWMP_PROXY_SWORD_GUARD_WALK_RIGHT,
    SWMP_PROXY_SHRINE_EXIT,
    SWMP_PROXY_AXE_CHARGED_SPIN,
    SWMP_PROXY_SPEAR_CHARGE_TIRED,
    SWMP_PROXY_COOK_GOOD,
    SWMP_PROXY_COOK_GREAT,
    SWMP_PROXY_COOK_BAD,
    SWMP_PROXY_COOK_GOOD_WAIT,
    SWMP_PROXY_COOK_GREAT_WAIT,
    SWMP_PROXY_COOK_BAD_WAIT,
    SWMP_PROXY_CAMP_SIT,
    SWMP_PROXY_CAMP_WAIT,
    SWMP_PROXY_CAMP_STAND,
    SWMP_PROXY_BOW_WALK,
    SWMP_PROXY_BOW_WALK_AIM,
    SWMP_PROXY_TORCH_WAIT,
    SWMP_PROXY_TORCH_WALK,
    SWMP_PROXY_TORCH_RUN,
    SWMP_PROXY_RUNE_READY,
    SWMP_PROXY_RUNE_CAST,
    SWMP_PROXY_MAGNESIS_START,
    SWMP_PROXY_MAGNESIS_HOLD,
    SWMP_PROXY_BOW_AIM_DOWN,
    SWMP_PROXY_BOW_AIM_UP,
    SWMP_PROXY_BOW_SHOOT_DOWN,
    SWMP_PROXY_BOW_SHOOT_UP,
    SWMP_PROXY_BOW_WALK_AIM_DOWN,
    SWMP_PROXY_BOW_WALK_AIM_UP,
    SWMP_PROXY_CLUB_SWING,
    SWMP_PROXY_CLUB_CHAIN_2,
    SWMP_PROXY_CLUB_CHAIN_3,
    SWMP_PROXY_CLUB_FINISH,
    SWMP_PROXY_SWORD_CHARGE_START,
    SWMP_PROXY_SWORD_CHARGE_START_LEFT,
    SWMP_PROXY_SWORD_CHARGE_START_CHAIN_3,
    SWMP_PROXY_SWORD_CHARGE_READY_LEFT,
    SWMP_PROXY_SWORD_CHARGE_LEFT,
    SWMP_PROXY_SWORD_CHARGE_TIRED,
    SWMP_PROXY_SPEAR_CHARGE_START,
    SWMP_PROXY_SPEAR_CHARGE_START_CHAIN,
    SWMP_PROXY_SPEAR_CHARGE_START_FINISH,
    SWMP_PROXY_SPEAR_CHARGE_THRUST,
    SWMP_PROXY_SPEAR_CHARGE_RUSH_THRUST,
    SWMP_PROXY_SWORD_SWING_ADVANCE,
    SWMP_PROXY_SWORD_CHAIN_2_ADVANCE,
    SWMP_PROXY_SWORD_CHAIN_3_ADVANCE,
    SWMP_PROXY_SWORD_FINISH_ADVANCE,
    SWMP_PROXY_CLUB_SWING_ADVANCE,
    SWMP_PROXY_CLUB_CHAIN_2_ADVANCE,
    SWMP_PROXY_CLUB_CHAIN_3_ADVANCE,
    SWMP_PROXY_CLUB_FINISH_ADVANCE,
    SWMP_PROXY_SPEAR_THRUST_ADVANCE,
    SWMP_PROXY_SPEAR_CHAIN_ADVANCE,
    SWMP_PROXY_SPEAR_FINISH_ADVANCE,
    SWMP_PROXY_LOCKON_WAIT,
    SWMP_PROXY_LOCKON_WALK_FORWARD,
    SWMP_PROXY_LOCKON_WALK_BACK,
    SWMP_PROXY_LOCKON_WALK_LEFT,
    SWMP_PROXY_LOCKON_WALK_RIGHT,
    SWMP_PROXY_BOW_HELD,
    SWMP_PROXY_SWORD_BATTLE_WAIT,
    SWMP_PROXY_AXE_BATTLE_WAIT,
    SWMP_PROXY_SPEAR_BATTLE_WAIT,
    SWMP_PROXY_SWORD_BATTLE_END,
    SWMP_PROXY_AXE_BATTLE_END,
    SWMP_PROXY_SPEAR_BATTLE_END,
    SWMP_PROXY_BOW_BATTLE_END,
    SWMP_PROXY_WHISTLE_CROUCH_MOVE,
    SWMP_PROXY_RUNE_WALK,
    SWMP_PROXY_RUNE_RUN,
    SWMP_PROXY_MAGNESIS_WALK,
    SWMP_PROXY_SCOPE_WAIT,
    SWMP_PROXY_SCOPE_WALK_FORWARD,
    SWMP_PROXY_SCOPE_WALK_BACK,
    SWMP_PROXY_SCOPE_WALK_LEFT,
    SWMP_PROXY_SCOPE_WALK_RIGHT,
    SWMP_PROXY_BOMB_READY,
    SWMP_PROXY_BOMB_HOLD,
    SWMP_PROXY_BOMB_WALK,
    SWMP_PROXY_BOMB_RUN,
    SWMP_PROXY_BOMB_THROW,
    SWMP_PROXY_BOMB_PUT,
    SWMP_PROXY_CUBE_HOLD,
    SWMP_PROXY_CUBE_WALK,
    SWMP_PROXY_CUBE_RUN,
    SWMP_PROXY_CUBE_THROW,
    SWMP_PROXY_CUBE_PUT,
    SWMP_PROXY_WALK_UP,
    SWMP_PROXY_WALK_DOWN,
    SWMP_PROXY_RUN_UP,
    SWMP_PROXY_RUN_DOWN,
    SWMP_PROXY_DASH_UP,
    SWMP_PROXY_DASH_DOWN,
    SWMP_PROXY_AXE_CHARGE_TIRED,
    SWMP_PROXY_KATANA_CHARGE_START,
    SWMP_PROXY_KATANA_CHARGE_READY,
    SWMP_PROXY_KATANA_CHARGE,
    SWMP_PROXY_FAN_CHARGE_START,
    SWMP_PROXY_FAN_CHARGE_READY,
    SWMP_PROXY_FAN_CHARGE,
    SWMP_PROXY_SLIDE_FORWARD,
    SWMP_PROXY_SLIDE_BACK,
    SWMP_PROXY_SLIDE_BRAKE_FORWARD,
    SWMP_PROXY_SLIDE_BRAKE_BACK,
    SWMP_PROXY_SLIDE_LAND_FORWARD,
    SWMP_PROXY_SLIDE_LAND_BACK,
    // Lock-on hops with a drawn one-handed weapon and a shield: the guard arms over the hop.
    SWMP_PROXY_GUARD_STEP,
    SWMP_PROXY_GUARD_STEP_LEFT,
    SWMP_PROXY_GUARD_STEP_RIGHT,
    SWMP_PROXY_GUARD_STEP_FORWARD,
    SWMP_PROXY_GUARD_STEP_BACK,
    SWMP_PROXY_GUARD_STEP_LAND,
    SWMP_PROXY_GUARD_STEP_LAND_LEFT,
    SWMP_PROXY_GUARD_STEP_LAND_RIGHT,
    SWMP_PROXY_GUARD_STEP_LAND_FORWARD,
    SWMP_PROXY_GUARD_STEP_LAND_BACK,
    SWMP_PROXY_GUARD_BACK_JUMP,
    SWMP_PROXY_GUARD_BACK_JUMP_LAND,
    SWMP_PROXY_GLIDE_LEFT,
    SWMP_PROXY_GLIDE_RIGHT,
    SWMP_PROXY_GLIDE_FORWARD,
    SWMP_PROXY_GLIDE_BACK,
    SWMP_PROXY_BOW_RUN,
    // The Slate cast toward a target to the side or behind, with the Slate in either hand.
    SWMP_PROXY_RUNE_CAST_LEFT,
    SWMP_PROXY_RUNE_CAST_RIGHT,
    SWMP_PROXY_RUNE_CAST_BACK,
    SWMP_PROXY_RUNE_CAST_RIGHT_HAND,
    SWMP_PROXY_RUNE_CAST_RIGHT_HAND_BACK,
    SWMP_PROXY_RUNE_CAST_RIGHT_HAND_BACK_RIGHT,
    // Opening a chest: lifting the lid (with the Slate in the other hand), and kicking it open from the side or
    // back. Without boots the kick hurts his foot. A crouched Link opens it from his crouch.
    SWMP_PROXY_CHEST_OPEN,
    SWMP_PROXY_CHEST_OPEN_SLATE,
    SWMP_PROXY_CHEST_KICK,
    SWMP_PROXY_CHEST_KICK_HURT,
    SWMP_PROXY_CHEST_OPEN_CROUCH_LEFT,
    SWMP_PROXY_CHEST_OPEN_CROUCH_RIGHT,
    SWMP_PROXY_CHEST_OPEN_SLATE_CROUCH_LEFT,
    SWMP_PROXY_CHEST_OPEN_SLATE_CROUCH_RIGHT,
    SWMP_PROXY_CHEST_PUNCH_HURT_CROUCH_LEFT,
    SWMP_PROXY_CHEST_PUNCH_HURT_CROUCH_RIGHT,
    SWMP_PROXY_ACTION_COUNT,
} SwmpProxyAction;

// The Remote Bomb shapes Link can hold. A cube uses its own hold, throw, and put clips.
typedef enum {
    SWMP_BOMB_NONE,
    SWMP_BOMB_ROUND,
    SWMP_BOMB_CUBE,
} SwmpBombShape;

const char *swmp_proxy_action_name(SwmpProxyAction action);
SwmpProxyAction swmp_proxy_action_clip(SwmpProxyAction action, const char *clip);
SwmpProxyAction swmp_proxy_sample_action(const char *state, const char *upper, SwmpGearSet gear,
                                         const SwmpGearPose *weapon_pose, const SwmpGearPose *bow_pose,
                                         bool shield_raised, SwmpBowAnimation bow_animation, float clip_duration);
SwmpProxyAction swmp_proxy_throw_action(const char *state, SwmpGearFamily family, float clip_duration);
// The base clip separates the post-attack battle stance and its return from the drawn idle.
SwmpProxyAction swmp_proxy_battle_action(SwmpProxyAction action, const char *clip, SwmpGearFamily family);
SwmpProxyAction swmp_proxy_carry_action(SwmpProxyAction action, unsigned count);
// The walk, run or sprint on a steep slope. slope is 1 uphill, -1 downhill and 0 on level ground.
SwmpProxyAction swmp_proxy_slope_action(SwmpProxyAction gait, int slope);
// Skidding down ground too steep to run on. The base clip gives Link's facing and whether he brakes.
// IDLE outside the native Slide states.
SwmpProxyAction swmp_proxy_slide_action(const char *state, const char *clip);
// The lock-on hop and its landing with the guard arms of a drawn one-handed weapon and a shield.
// Other actions are returned unchanged.
SwmpProxyAction swmp_proxy_guard_hop(SwmpProxyAction action);
// Remote Bomb creation, carry, release, and detonation over the native base and upper states.
// shape is the bomb in Link's hands, or the one he just released. IDLE when no bomb state applies.
SwmpProxyAction swmp_proxy_bomb_action(const char *state, const char *upper, SwmpBombShape shape);
SwmpBombShape swmp_bomb_shape(const char *actor);
// The pillar Cryonis raises from water.
bool swmp_ice_block(const char *actor);
// The arrow a stock arrow actor (NormalArrow, FireArrow, ...) is, or SWMP_ARROW_NONE.
SwmpArrow swmp_arrow_kind(const char *actor);
// The element of a magic rod's bullet (FireRodLv1Fire, IceRodLv2Ice, ThunderRodLv1Thunder, ...), or
// SWMP_PVP_ELEMENT_NONE for another actor.
SwmpPvpElement swmp_rod_bullet_element(const char *actor);
// Whether a gear ID is one of the six magic rods, whose swings fire elemental bullets.
bool swmp_magic_rod(uint16_t gear);
// The element of the Flameblade, Frostblade and Thunderblade and their two-handed and spear forms, or
// SWMP_PVP_ELEMENT_NONE.
SwmpPvpElement swmp_blade_element(uint16_t gear);
bool swmp_bomb_hold_action(SwmpProxyAction action);
// The stock actors of a horse's body, mane, saddle and reins. Index 0 is none. Peers send the indices.
typedef enum {
    SWMP_HORSE_PART_ACTOR,
    SWMP_HORSE_PART_MANE,
    SWMP_HORSE_PART_SADDLE,
    SWMP_HORSE_PART_REINS,
    SWMP_HORSE_PART_STATE,  // a native animation state
} SwmpHorsePart;
const char *swmp_horse_part(SwmpHorsePart part, uint8_t index);  // "" for none or an unknown index
uint8_t swmp_horse_part_index(SwmpHorsePart part, const char *name);
const char *swmp_horse_gait_name(SwmpHorseGait gait);
SwmpHorseGait swmp_horse_gait(const char *state);
SwmpProxyAction swmp_horse_rider_action(SwmpHorseGait gait, const char *base, const char *lower, const char *upper,
                                       SwmpGearFamily family, bool left);
// Build uncompressed RomFS resources from the local game's data. The caller owns the result.
uint8_t *swmp_proxy_pack(const uint8_t *src, size_t size, const uint8_t *target, size_t target_size,
                         bool in_place, bool shrine_exit, bool campfire, bool *interactable, size_t *out_size);
uint8_t *swmp_proxy_animation(const uint8_t *src, size_t size, size_t *out_size);
uint8_t *swmp_horse_animation(const uint8_t *src, size_t size, size_t *out_size);
uint8_t *swmp_gear_pack(const SwmpGearAsset *asset, const uint8_t *src, size_t size,
                        const uint8_t *gear, size_t gear_size, size_t *out_size);
uint16_t swmp_gear_identity(SwmpGearSlot slot, const char *name);
uint32_t swmp_item_identity(const char *name);
bool swmp_gear_catalog(const uint8_t *src, size_t size, SwmpGearCatalog *out);
uint8_t *swmp_gear_model_pack(SwmpGearModel *asset, const uint8_t *src, size_t size,
                              const uint8_t *gear, size_t gear_size, size_t *out_size);
bool swmp_armor_catalog(const uint8_t *src, size_t size, SwmpArmorCatalog *out);
uint32_t swmp_armor_identity(const SwmpArmorCatalog *catalog, SwmpArmorSlot slot, const char *native_name);
// A native armor piece's defense, 0 for an unknown one.
unsigned swmp_armor_defense(const SwmpArmorCatalog *catalog, SwmpArmorSlot slot, const char *native_name);
// native is the stock armor actor pack, or NULL. The alias keeps its cloth and support-bone physics.
uint8_t *swmp_armor_pack(SwmpArmorAsset *asset, const uint8_t *src, size_t size,
                         const uint8_t *native, size_t native_size,
                         bool in_place, bool shrine_exit, bool campfire, size_t *out_size);
uint8_t *swmp_proxy_actor_info(const uint8_t *src, size_t size, unsigned gear_mask, bool interactable,
                              const SwmpGearCatalog *gear, const SwmpArmorCatalog *armor, size_t *out_size);
struct RtRomfsBuild;
// The remote Link's RomFS files (runtime/multiplayer_romfs.c), made at each boot from the player's own game files
void swmp_romfs_build(const struct RtRomfsBuild *fs);
bool swmp_romfs_proxy_ready(void);
bool swmp_romfs_gear_ready(unsigned asset);
const SwmpGearModel *swmp_romfs_gear_model(uint32_t id);
const SwmpArmorCatalog *swmp_romfs_armor_catalog(void);
