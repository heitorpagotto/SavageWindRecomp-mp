#include <stdio.h>

#include "multiplayer_assets.h"

static int failures;

static void expect_action(SwmpProxyAction actual, SwmpProxyAction expected) {
    if (actual == expected) return;
    fprintf(stderr, "multiplayer animation: expected %s, got %s\n",
            swmp_proxy_action_name(expected), swmp_proxy_action_name(actual));
    failures++;
}

int main(void) {
    SwmpGearSet gear = {.id = {SWMP_GEAR_ID(SPEAR, 2), SWMP_GEAR_ID(SHIELD, 14), SWMP_GEAR_ID(BOW, 72)}};
    // Before a bow reaches the hand, the stowed spear can enter the melee hand-height range.
    SwmpGearPose spear = {.offset_mm = {-623, 547, -200}};
    SwmpGearPose bow = {.offset_mm = {9, 1090, -118}};
    expect_action(swmp_proxy_sample_action("WeaponEquipOn", "", gear, &spear, &bow, false, SWMP_BOW_ANIM_NONE, 20),
                  SWMP_PROXY_BOW_DRAW);
    expect_action(swmp_proxy_sample_action("WeaponEquipOn", "", gear, &spear, &bow, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_sample_action("WeaponEquipOn", "", gear, &spear, &bow, false, SWMP_BOW_ANIM_NONE, 32),
                  SWMP_PROXY_SPEAR_DRAW);
    expect_action(swmp_proxy_sample_action("WeaponEquipOn", "", gear, &spear, &bow, false, SWMP_BOW_ANIM_NONE, 16),
                  SWMP_PROXY_SHIELD_DRAW);
    SwmpGearPose held_bow = {.offset_mm = {-250, 750, 320}};
    expect_action(swmp_proxy_sample_action("MoveAttention", "MoveAttentionUpper", gear,
                                           &spear, &held_bow, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_BOW_WALK);
    expect_action(swmp_proxy_sample_action("MoveAttention", "MoveAttentionUpper", gear,
                                           &spear, &held_bow, true, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_SHIELD_WALK_FORWARD);
    expect_action(swmp_proxy_sample_action("MoveAttention", "BowCharge", gear,
                                           &spear, &held_bow, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_BOW_WALK_AIM);
    expect_action(swmp_proxy_sample_action("Wait", "WaitUpper", gear,
                                           NULL, &held_bow, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_BOW_HELD);
    expect_action(swmp_proxy_sample_action("Move", "MoveUpper", gear,
                                           &spear, &held_bow, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_BOW_WALK);
    expect_action(swmp_proxy_sample_action("Wait", "WaitUpper", gear,
                                           NULL, &bow, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_sample_action("Move", "MoveUpper", gear,
                                           NULL, &bow, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_WALK);
    SwmpGearPose swinging_bow = {.offset_mm = {249, 718, 7}};
    expect_action(swmp_proxy_sample_action("Move", "MoveUpper", gear, NULL, &swinging_bow,
                                           false, SWMP_BOW_ANIM_EQUIPPED, 0), SWMP_PROXY_BOW_WALK);
    expect_action(swmp_proxy_sample_action("Move", "MoveUpper", gear, NULL, &swinging_bow,
                                           false, SWMP_BOW_ANIM_HOLD, 0), SWMP_PROXY_WALK);
    expect_action(swmp_proxy_sample_action("WaitAttention", "", (SwmpGearSet){0},
                                           NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_LOCKON_WAIT);
    expect_action(swmp_proxy_sample_action("MoveAttention", "", (SwmpGearSet){0},
                                           NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_LOCKON_WALK_FORWARD);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_FINISH, "Sword_Blunt_Attack_SF_Advance"),
                  SWMP_PROXY_CLUB_FINISH_ADVANCE);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_FINISH, "Sword_Attack_SF"),
                  SWMP_PROXY_SWORD_FINISH);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_SWING, "Sword_Blunt_Attack_S1"),
                  SWMP_PROXY_CLUB_SWING);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_CHAIN_2, "Sword_Blunt_Attack_S2"),
                  SWMP_PROXY_CLUB_CHAIN_2);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_CHAIN_3, "Sword_Blunt_Attack_S3"),
                  SWMP_PROXY_CLUB_CHAIN_3);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_CHARGE_READY, "Sword_Charge_S3"),
                  SWMP_PROXY_SWORD_CHARGE_START_CHAIN_3);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_CHARGE, "Sword_Attack_Charge_L"),
                  SWMP_PROXY_SWORD_CHARGE_LEFT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SPEAR_CHARGE_READY, "Spear_Charge_S2"),
                  SWMP_PROXY_SPEAR_CHARGE_START_CHAIN);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SPEAR_CHARGE, "Spear_Attack_S1"),
                  SWMP_PROXY_SPEAR_CHARGE_THRUST);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SPEAR_CHARGE, "Spear_Attack_Just_Rush2"),
                  SWMP_PROXY_SPEAR_CHARGE_RUSH_THRUST);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SPEAR_CHAIN_4, "Spear_Attack_S2_Advance"),
                  SWMP_PROXY_SPEAR_CHAIN_ADVANCE);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_SWORD_CHAIN_2, "Sword_Attack_S3"),
                  SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_LOCKON_WALK_FORWARD, "Nml_Lockon_Walk_R"),
                  SWMP_PROXY_LOCKON_WALK_RIGHT);
    expect_action(swmp_proxy_sample_action("GetCookingGood", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 183),
                  SWMP_PROXY_COOK_GOOD);
    expect_action(swmp_proxy_sample_action("SitDownSt", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_CAMP_SIT);
    expect_action(swmp_proxy_sample_action("Demo007_1-C02-Link-A-0", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 60),
                  SWMP_PROXY_CAMP_STAND);
    expect_action(swmp_proxy_sample_action("Wait", "ItemCommonReady", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_RUNE_READY);
    expect_action(swmp_proxy_sample_action("CutCharge", "", gear, &spear, NULL, false, SWMP_BOW_ANIM_NONE, 42),
                  SWMP_PROXY_SPEAR_CHARGE);
    expect_action(swmp_proxy_sample_action("CutChargeF", "", gear, &spear, NULL, false, SWMP_BOW_ANIM_NONE, 60),
                  SWMP_PROXY_SPEAR_CHARGE_TIRED);
    SwmpGearSet axe = {.id = {SWMP_GEAR_ID(LSWORD, 32)}};
    expect_action(swmp_proxy_sample_action("CutChargeLswordSpin", "", axe, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 12),
                  SWMP_PROXY_AXE_CHARGE_READY);
    expect_action(swmp_proxy_sample_action("CutChargeLswordSpin", "", axe, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 60),
                  SWMP_PROXY_AXE_CHARGED_SPIN);
    expect_action(swmp_proxy_sample_action("CutCharge", "", axe, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 45),
                  SWMP_PROXY_AXE_SPIN);
    expect_action(swmp_proxy_sample_action("WaitAttention", "", gear, NULL, NULL, true, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SHIELD_GUARD);
    expect_action(swmp_proxy_sample_action("GuardFailHit", "", gear, NULL, NULL, true, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SHIELD_HIT);
    expect_action(swmp_proxy_sample_action("SurfingSlide", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SURF_RIDE);
    expect_action(swmp_proxy_sample_action("CutShieldRide", "BowCharge", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 53),
                  SWMP_PROXY_SURF_ATTACK);
    expect_action(swmp_proxy_sample_action("SurfingAir", "CutShieldRide", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SURF_ATTACK);
    expect_action(swmp_proxy_sample_action("StaminaOut", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 20),
                  SWMP_PROXY_STAMINA_OUT_START);
    expect_action(swmp_proxy_sample_action("StaminaOut", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 44),
                  SWMP_PROXY_STAMINA_OUT_WAIT);
    expect_action(swmp_proxy_sample_action("StaminaOutEd", "BowCharge", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 70),
                  SWMP_PROXY_STAMINA_OUT_END);
    expect_action(swmp_proxy_sample_action("Wait", "HorseCall", (SwmpGearSet){0}, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_WHISTLE);
    expect_action(swmp_proxy_sample_action("Move", "HorseCall", (SwmpGearSet){0}, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_WHISTLE_MOVE);
    expect_action(swmp_proxy_sample_action("SquatWait", "HorseCall", (SwmpGearSet){0}, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_WHISTLE_CROUCH);
    expect_action(swmp_proxy_sample_action("ClimbSlip", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 30),
                  SWMP_PROXY_CLIMB_SLIP);
    expect_action(swmp_proxy_sample_action("ClimbSlip", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 18),
                  SWMP_PROXY_CLIMB_SLIP_FALL);
    expect_action(swmp_proxy_sample_action("ClimbMove", "HorseCall", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_CLIMB_MOVE);

    SwmpGearSet sword_shield = {.id = {SWMP_GEAR_ID(SWORD, 1), SWMP_GEAR_ID(SHIELD, 14)}};
    SwmpGearPose drawn_sword = {.offset_mm = {-500, 750, 120}};
    SwmpGearPose stowed_sword = {.offset_mm = {-250, 1120, -200}};
    expect_action(swmp_proxy_sample_action("MoveAttention", "MoveAttentionUpper", sword_shield,
                                           &drawn_sword, NULL, true, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_SWORD_GUARD_WALK_FORWARD);
    expect_action(swmp_proxy_sample_action("WaitAttention", "WaitAttentionUpper", sword_shield,
                                           &drawn_sword, NULL, true, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_SWORD_GUARD);
    expect_action(swmp_proxy_sample_action("MoveAttention", "MoveAttentionUpper", sword_shield,
                                           &stowed_sword, NULL, true, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_SHIELD_WALK_FORWARD);
    expect_action(swmp_proxy_sample_action("MoveAttention", "MoveAttentionUpper", sword_shield,
                                           &drawn_sword, NULL, false, SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_LOCKON_WALK_FORWARD);
    expect_action(swmp_proxy_sample_action("LadderWait", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_LADDER_WAIT);
    expect_action(swmp_proxy_sample_action("LadderUp", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_LADDER_UP);
    expect_action(swmp_proxy_sample_action("LadderDown", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_LADDER_DOWN);
    expect_action(swmp_proxy_sample_action("ClimbTreeTopSharp", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_POLE_HOLD);
    expect_action(swmp_proxy_sample_action("Warp", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_WARP_DEPART);
    expect_action(swmp_proxy_sample_action("ClimbEd", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 24),
                  SWMP_PROXY_CLIMB_MANTLE);
    expect_action(swmp_proxy_sample_action("WaterDiveJump", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 30),
                  SWMP_PROXY_WATER_DIVE);
    expect_action(swmp_proxy_sample_action("SwimWait", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 24),
                  SWMP_PROXY_WATER_SURFACE);
    expect_action(swmp_proxy_sample_action("SwimWait", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 30),
                  SWMP_PROXY_SWIM_WAIT);
    expect_action(swmp_proxy_sample_action("SwimJumpSt", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 30),
                  SWMP_PROXY_SWIM_JUMP);
    expect_action(swmp_proxy_sample_action("SwimJump", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 30),
                  SWMP_PROXY_SWIM_JUMP);
    gear.id[SWMP_GEAR_SHIELD] = 0;
    expect_action(swmp_proxy_sample_action("GuardBreak", "", gear, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SHIELD_BREAK);

    expect_action(swmp_proxy_throw_action("WeaponThrowCharge", SWMP_GEAR_FAMILY_SWORD, 20),
                  SWMP_PROXY_SWORD_THROW_WINDUP);
    expect_action(swmp_proxy_throw_action("WeaponThrowCharge", SWMP_GEAR_FAMILY_LSWORD, 24),
                  SWMP_PROXY_LSWORD_THROW_WINDUP);
    expect_action(swmp_proxy_throw_action("WeaponThrowCharge", SWMP_GEAR_FAMILY_SPEAR, 20),
                  SWMP_PROXY_SPEAR_THROW_WINDUP);
    expect_action(swmp_proxy_throw_action("WeaponThrowCharge", SWMP_GEAR_FAMILY_SWORD, 36),
                  SWMP_PROXY_SWORD_THROW_AIM);
    expect_action(swmp_proxy_throw_action("WeaponThrowCharge", SWMP_GEAR_FAMILY_LSWORD, 36),
                  SWMP_PROXY_LSWORD_THROW_AIM);
    expect_action(swmp_proxy_throw_action("WeaponThrowCharge", SWMP_GEAR_FAMILY_SPEAR, 36),
                  SWMP_PROXY_SPEAR_THROW_AIM);
    expect_action(swmp_proxy_throw_action("WeaponThrow", SWMP_GEAR_FAMILY_SWORD, 28),
                  SWMP_PROXY_SWORD_THROW_RELEASE);
    expect_action(swmp_proxy_throw_action("WeaponThrow", SWMP_GEAR_FAMILY_LSWORD, 34),
                  SWMP_PROXY_LSWORD_THROW_RELEASE);
    expect_action(swmp_proxy_throw_action("WeaponThrow", SWMP_GEAR_FAMILY_SPEAR, 28),
                  SWMP_PROXY_SPEAR_THROW_RELEASE);
    expect_action(swmp_proxy_throw_action("WeaponThrow", SWMP_GEAR_FAMILY_SWORD, 21),
                  SWMP_PROXY_SWORD_SWING);
    expect_action(swmp_proxy_throw_action("WeaponThrow", SWMP_GEAR_FAMILY_LSWORD, 60),
                  SWMP_PROXY_AXE_SWING);
    expect_action(swmp_proxy_throw_action("WeaponThrowCatch", SWMP_GEAR_FAMILY_SWORD, 27),
                  SWMP_PROXY_SWORD_THROW_CATCH);
    expect_action(swmp_proxy_throw_action("WeaponThrowCatch", SWMP_GEAR_FAMILY_LSWORD, 27),
                  SWMP_PROXY_LSWORD_THROW_CATCH);
    expect_action(swmp_proxy_throw_action("WeaponThrowCatch", SWMP_GEAR_FAMILY_SPEAR, 27),
                  SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_throw_action("WeaponThrow", SWMP_GEAR_FAMILY_NONE, 28),
                  SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_carry_action(SWMP_PROXY_IDLE, 2), SWMP_PROXY_HOLD_FEW);
    expect_action(swmp_proxy_carry_action(SWMP_PROXY_WALK, 5), SWMP_PROXY_WALK_HOLD_MANY);
    expect_action(swmp_proxy_carry_action(SWMP_PROXY_RUN, 2), SWMP_PROXY_RUN_HOLD_FEW);
    // Steep ground selects the slope clips. Held materials keep the level carry gait.
    expect_action(swmp_proxy_slope_action(SWMP_PROXY_WALK, 1), SWMP_PROXY_WALK_UP);
    expect_action(swmp_proxy_slope_action(SWMP_PROXY_RUN, -1), SWMP_PROXY_RUN_DOWN);
    expect_action(swmp_proxy_slope_action(SWMP_PROXY_DASH_UP, -1), SWMP_PROXY_DASH_DOWN);
    expect_action(swmp_proxy_slope_action(SWMP_PROXY_DASH_UP, 0), SWMP_PROXY_DASH);
    expect_action(swmp_proxy_slope_action(SWMP_PROXY_IDLE, 1), SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_carry_action(SWMP_PROXY_WALK_DOWN, 1), SWMP_PROXY_WALK_HOLD_FEW);
    expect_action(swmp_proxy_carry_action(SWMP_PROXY_DASH_UP, 4), SWMP_PROXY_RUN_HOLD_MANY);
    // Native Slide on ground too steep to run on. The base clip gives the facing and the brake.
    expect_action(swmp_proxy_slide_action("Slide", "Slide_F_70"), SWMP_PROXY_SLIDE_FORWARD);
    expect_action(swmp_proxy_slide_action("Slide", "Slide_B_50"), SWMP_PROXY_SLIDE_BACK);
    expect_action(swmp_proxy_slide_action("Slide", "Slide_B_Brake_0"), SWMP_PROXY_SLIDE_BRAKE_BACK);
    expect_action(swmp_proxy_slide_action("Slide", "Slide_F_Brake_50"), SWMP_PROXY_SLIDE_BRAKE_FORWARD);
    expect_action(swmp_proxy_slide_action("SlideLand", "Slide_Land_B_50"), SWMP_PROXY_SLIDE_LAND_BACK);
    expect_action(swmp_proxy_slide_action("SlideLand", "Slide_Land_F"), SWMP_PROXY_SLIDE_LAND_FORWARD);
    expect_action(swmp_proxy_slide_action("SlippingDown", "Slide_F_50"), SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_slide_action("Move", "Nml_Move_Run"), SWMP_PROXY_IDLE);
    // The Windcleaver holds its charge. The base clip separates the large-sword charge styles.
    SwmpGearSet cleaver = {.id = {SWMP_GEAR_ID(LSWORD, 74)}};
    expect_action(swmp_proxy_sample_action("CutChargeWait", "", cleaver, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_KATANA_CHARGE_READY);
    expect_action(swmp_proxy_sample_action("CutCharge", "", cleaver, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 48),
                  SWMP_PROXY_AXE_SPIN);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_KATANA_CHARGE_READY, "Lsword_Katana_Charge"),
                  SWMP_PROXY_KATANA_CHARGE_START);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_KATANA_CHARGE_READY, "Lsword_Uchiwa_Charge_Wait"),
                  SWMP_PROXY_FAN_CHARGE_READY);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_AXE_SPIN, "Lsword_Katana_Attack_Charge"), SWMP_PROXY_KATANA_CHARGE);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_AXE_SPIN, "Lsword_Attack_Charge_Tired"), SWMP_PROXY_AXE_CHARGE_TIRED);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_AXE_SPIN, "Lsword_Attack_Charge"), SWMP_PROXY_AXE_SPIN);
    expect_action(swmp_proxy_carry_action(SWMP_PROXY_PUT_MATERIALS, 0), SWMP_PROXY_PUT_MATERIALS);
    expect_action(swmp_horse_rider_action(swmp_horse_gait("Move_Gear3"), "HorseRun", "", "", SWMP_GEAR_FAMILY_NONE, false),
                  SWMP_PROXY_HORSE_CANTER);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_WALK, "HorseRun", "CutHorseRide", "", SWMP_GEAR_FAMILY_SWORD, false),
                  SWMP_PROXY_HORSE_SWORD_RIGHT);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_WAIT, "CutHorseRide", "", "", SWMP_GEAR_FAMILY_LSWORD, true),
                  SWMP_PROXY_HORSE_LSWORD_LEFT);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_TROT, "HorseRun", "", "CutChargeHorseRide", SWMP_GEAR_FAMILY_SPEAR, false),
                  SWMP_PROXY_HORSE_SPEAR_RIGHT);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_WALK, "HorseRun", "AimHorseLowerF", "BowReload", SWMP_GEAR_FAMILY_NONE, false),
                  SWMP_PROXY_HORSE_BOW_LOAD);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_WALK, "HorseRun", "AimHorseLowerB", "BowCharge", SWMP_GEAR_FAMILY_NONE, false),
                  SWMP_PROXY_HORSE_BOW_BACK_AIM);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_TROT, "HorseRun", "AimHorseLowerF", "BowShoot", SWMP_GEAR_FAMILY_NONE, false),
                  SWMP_PROXY_HORSE_BOW_SHOOT);
    expect_action(swmp_horse_rider_action(SWMP_HORSE_TROT, "HorseRun", "", "HorseBowEndUpper", SWMP_GEAR_FAMILY_NONE, false),
                  SWMP_PROXY_HORSE_BOW_END);
    // Upper-slot states over crouching, walking and lock-on gaits.
    SwmpGearSet none = {0};
    expect_action(swmp_proxy_sample_action("SquatWait", "HorseCall", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_WHISTLE_CROUCH);
    expect_action(swmp_proxy_sample_action("SquatMove", "HorseCall", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_WHISTLE_CROUCH_MOVE);
    expect_action(swmp_proxy_sample_action("Wait", "ItemCommonReady", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_RUNE_READY);
    expect_action(swmp_proxy_sample_action("Move", "ItemCommonReady", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_RUNE_WALK);
    expect_action(swmp_proxy_sample_action("Move", "MagneCatchWait", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_MAGNESIS_WALK);
    expect_action(swmp_proxy_sample_action("WaitAttention", "ItemScopeReady", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SCOPE_WAIT);
    expect_action(swmp_proxy_sample_action("MoveAttention", "ItemScopeReady", none, NULL, NULL, false, SWMP_BOW_ANIM_NONE, 0),
                  SWMP_PROXY_SCOPE_WALK_FORWARD);
    // The post-attack battle stance plays in WaitAttention and returns through Wait.
    SwmpGearSet sword = {.id = {SWMP_GEAR_ID(SWORD, 2)}};
    SwmpGearPose drawn = {.offset_mm = {-120, 800, 150}};
    SwmpProxyAction ready = swmp_proxy_sample_action("WaitAttention", "WaitAttentionUpper", sword, &drawn, NULL, false,
                                                     SWMP_BOW_ANIM_NONE, 0);
    expect_action(ready, SWMP_PROXY_SWORD_READY);
    expect_action(swmp_proxy_battle_action(ready, "Nml_LockonBattle_Wait", SWMP_GEAR_FAMILY_SWORD),
                  SWMP_PROXY_SWORD_BATTLE_WAIT);
    expect_action(swmp_proxy_battle_action(ready, "Nml_LockonBattleToWait", SWMP_GEAR_FAMILY_SWORD),
                  SWMP_PROXY_SWORD_BATTLE_END);
    expect_action(swmp_proxy_battle_action(SWMP_PROXY_AXE_READY, "Nml_LockonBattle_Wait", SWMP_GEAR_FAMILY_LSWORD),
                  SWMP_PROXY_AXE_BATTLE_WAIT);
    expect_action(swmp_proxy_battle_action(SWMP_PROXY_SPEAR_READY, "Nml_LockonBattleToWait", SWMP_GEAR_FAMILY_SPEAR),
                  SWMP_PROXY_SPEAR_BATTLE_END);
    expect_action(swmp_proxy_battle_action(SWMP_PROXY_BOW_HELD, "Nml_LockonBattleToWait", SWMP_GEAR_FAMILY_NONE),
                  SWMP_PROXY_BOW_BATTLE_END);
    expect_action(swmp_proxy_battle_action(SWMP_PROXY_BOW_READY, "BowNoArrorw_Lockon_Wait", SWMP_GEAR_FAMILY_NONE),
                  SWMP_PROXY_BOW_READY);
    expect_action(swmp_proxy_battle_action(ready, "Nml_Wait", SWMP_GEAR_FAMILY_SWORD), SWMP_PROXY_SWORD_READY);
    expect_action(swmp_proxy_battle_action(SWMP_PROXY_LOCKON_WAIT, "Nml_LockonBattle_Wait", SWMP_GEAR_FAMILY_NONE),
                  SWMP_PROXY_LOCKON_WAIT);
    expect_action(swmp_proxy_battle_action(ready, NULL, SWMP_GEAR_FAMILY_SWORD), SWMP_PROXY_SWORD_READY);
    // Remote Bombs: creation and carry play in the upper slot, throw, put, and detonation in the base.
    if (swmp_bomb_shape("RemoteBomb2") != SWMP_BOMB_ROUND || swmp_bomb_shape("RemoteBombCube") != SWMP_BOMB_CUBE ||
        swmp_bomb_shape("Obj_RemoteBomb") != SWMP_BOMB_NONE || swmp_bomb_shape(NULL) != SWMP_BOMB_NONE) {
        fprintf(stderr, "multiplayer animation: bomb shapes\n");
        failures++;
    }
    // PvP: the elemental blades of each melee family carry their element, a plain sword or a rod none.
    if (swmp_blade_element(SWMP_GEAR_ID(SWORD, 33)) != SWMP_PVP_ELEMENT_FIRE ||
        swmp_blade_element(SWMP_GEAR_ID(LSWORD, 34)) != SWMP_PVP_ELEMENT_ICE ||
        swmp_blade_element(SWMP_GEAR_ID(SPEAR, 35)) != SWMP_PVP_ELEMENT_SHOCK ||
        swmp_blade_element(SWMP_GEAR_ID(SWORD, 32)) != SWMP_PVP_ELEMENT_NONE ||
        swmp_blade_element(SWMP_GEAR_ID(SWORD, 60)) != SWMP_PVP_ELEMENT_NONE ||
        swmp_blade_element(SWMP_GEAR_ID(BOW, 33)) != SWMP_PVP_ELEMENT_NONE) {
        fprintf(stderr, "multiplayer animation: blade elements\n");
        failures++;
    }
    expect_action(swmp_proxy_bomb_action("Wait", "ItemBombReady", SWMP_BOMB_NONE), SWMP_PROXY_BOMB_READY);
    expect_action(swmp_proxy_bomb_action("Wait", "GrabWait", SWMP_BOMB_ROUND), SWMP_PROXY_BOMB_HOLD);
    expect_action(swmp_proxy_bomb_action("Move", "GrabWait", SWMP_BOMB_ROUND), SWMP_PROXY_BOMB_WALK);
    expect_action(swmp_proxy_bomb_action("Move", "GrabWait", SWMP_BOMB_CUBE), SWMP_PROXY_CUBE_WALK);
    expect_action(swmp_proxy_bomb_action("GrabThrow", "", SWMP_BOMB_CUBE), SWMP_PROXY_CUBE_THROW);
    expect_action(swmp_proxy_bomb_action("GrabStand", "", SWMP_BOMB_ROUND), SWMP_PROXY_BOMB_PUT);
    expect_action(swmp_proxy_bomb_action("ItemBombStart", "ItemBombStart", SWMP_BOMB_NONE), SWMP_PROXY_RUNE_CAST);
    // A pot or a barrel keeps the prop carry states.
    expect_action(swmp_proxy_bomb_action("GrabThrow", "", SWMP_BOMB_NONE), SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_bomb_action("Wait", "WaitUpper", SWMP_BOMB_ROUND), SWMP_PROXY_IDLE);
    if (!swmp_bomb_hold_action(SWMP_PROXY_CUBE_RUN) || swmp_bomb_hold_action(SWMP_PROXY_BOMB_THROW)) {
        fprintf(stderr, "multiplayer animation: bomb hold states\n");
        failures++;
    }
    // A drawn sword with a shield keeps the guard arms through every lock-on hop.
    expect_action(swmp_proxy_guard_hop(SWMP_PROXY_STEP_LEFT), SWMP_PROXY_GUARD_STEP_LEFT);
    expect_action(swmp_proxy_guard_hop(SWMP_PROXY_STEP_LAND_BACK), SWMP_PROXY_GUARD_STEP_LAND_BACK);
    expect_action(swmp_proxy_guard_hop(SWMP_PROXY_STEP), SWMP_PROXY_GUARD_STEP);
    expect_action(swmp_proxy_guard_hop(SWMP_PROXY_BACK_JUMP_LAND), SWMP_PROXY_GUARD_BACK_JUMP_LAND);
    expect_action(swmp_proxy_guard_hop(SWMP_PROXY_SWORD_GUARD), SWMP_PROXY_SWORD_GUARD);
    // The glide lean and the Slate cast direction come from the native base clip.
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_GLIDE, "Float_Float_L"), SWMP_PROXY_GLIDE_LEFT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_GLIDE, "Float_Float_B"), SWMP_PROXY_GLIDE_BACK);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_GLIDE, "Float_Float"), SWMP_PROXY_GLIDE);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_GLIDE, "Float_Float_F_Kokko"), SWMP_PROXY_IDLE);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_RUNE_CAST, "Item_IceMaker_Start_R_HandL"), SWMP_PROXY_RUNE_CAST_RIGHT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_RUNE_CAST, "Item_IceMaker_Start_BR_HandR"),
                  SWMP_PROXY_RUNE_CAST_RIGHT_HAND_BACK_RIGHT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_RUNE_CAST, "Item_IceMaker_Start_F_HandL"), SWMP_PROXY_RUNE_CAST);
    // Chest openings come from their native states. The crouched clips are variants of the same state.
    expect_action(swmp_proxy_sample_action("GetTreasurebox_Unlock", "", (SwmpGearSet){0}, NULL, NULL, false,
                                           SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_CHEST_OPEN);
    expect_action(swmp_proxy_sample_action("GetTreasurebox_Kick_Damage", "", (SwmpGearSet){0}, NULL, NULL, false,
                                           SWMP_BOW_ANIM_NONE, 0), SWMP_PROXY_CHEST_KICK_HURT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_CHEST_OPEN, "Demo_Get_Unlock_Treasurebox_Squat_FootR"),
                  SWMP_PROXY_CHEST_OPEN_CROUCH_RIGHT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_CHEST_KICK, "Demo_Get_Punch_Treasurebox_Damage_Squat_FootL"),
                  SWMP_PROXY_CHEST_PUNCH_HURT_CROUCH_LEFT);
    expect_action(swmp_proxy_action_clip(SWMP_PROXY_CHEST_OPEN_SLATE, "Nml_Wait_LookD"), SWMP_PROXY_IDLE);
    if (!swmp_ice_block("Obj_IceMakerBlock") || swmp_ice_block("Obj_IceMaker") || swmp_ice_block(NULL)) {
        fprintf(stderr, "multiplayer animation: Cryonis pillar name\n");
        failures++;
    }
    if (!failures) puts("multiplayer animation selector: ok");
    return failures != 0;
}
