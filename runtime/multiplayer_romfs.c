// The remote Link's RomFS files: the proxy actor, its in-place animations, gear and armor aliases and the actor table
// entries for them, made at each boot from the player's own game files (runtime/ext.h RtRomfsBuild). Only the virtual
// RomFS gains them: the installed files and the stock actor entries stay as they are. A mod layer that has one of
// these paths keeps it, and that part of the remote Link stays off.
#ifdef SW_MULTIPLAYER

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ext.h"
#include "game_sites.h"
#include "hle.h"
#include "multiplayer_assets.h"
#include "rt.h"

static struct {
    uint8_t *proxy_pack, *actor_info, *animation, *horse_animation, *shrine_animation, *camp_animation;
    uint8_t *gear[SWMP_VISUAL_ASSET_COUNT];
    SwmpGearCatalog equipment;
    uint8_t *equipment_packs[SWMP_MAX_GEAR_MODELS];
    SwmpArmorCatalog armor;
    uint8_t *armor_packs[SWMP_MAX_ARMOR_MODELS];
} g_romfs;

static _Atomic bool proxy_ready;
static _Atomic unsigned gear_ready;

bool swmp_romfs_proxy_ready(void) { return atomic_load(&proxy_ready); }

bool swmp_romfs_gear_ready(unsigned asset) {
    return asset < SWMP_VISUAL_ASSET_COUNT && (atomic_load(&gear_ready) & (1u << asset));
}

const SwmpGearModel *swmp_romfs_gear_model(uint32_t id) {
    if (!atomic_load(&proxy_ready)) return NULL;
    const SwmpGearCatalog *catalog = &g_romfs.equipment;
    unsigned lo = 0, hi = catalog->count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        const SwmpGearModel *asset = &catalog->models[mid];
        if (asset->id == id) return asset->ready ? asset : NULL;
        if (asset->id < id) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

const SwmpArmorCatalog *swmp_romfs_armor_catalog(void) {
    return atomic_load(&proxy_ready) ? &g_romfs.armor : NULL;
}

static void discard_equipment(void) {
    for (unsigned i = 0; i < g_romfs.equipment.count; i++) {
        free(g_romfs.equipment_packs[i]);
        g_romfs.equipment_packs[i] = NULL;
    }
    g_romfs.equipment.count = 0;
}

static void discard_armor(void) {
    for (unsigned i = 0; i < g_romfs.armor.model_count; i++) {
        free(g_romfs.armor_packs[i]);
        g_romfs.armor_packs[i] = NULL;
    }
    g_romfs.armor = (SwmpArmorCatalog){0};
}

// Reboot: the next boot makes its own files when the game opens the RomFS again (fs.c drops its index first).
RT_ON_RESET(swmp_romfs_reset) {
    atomic_store(&proxy_ready, false);
    atomic_store(&gear_ready, 0);
    free(g_romfs.proxy_pack);
    free(g_romfs.actor_info);
    free(g_romfs.animation);
    free(g_romfs.horse_animation);
    free(g_romfs.shrine_animation);
    free(g_romfs.camp_animation);
    for (unsigned i = 1; i < SWMP_VISUAL_ASSET_COUNT; i++) free(g_romfs.gear[i]);
    discard_equipment();
    discard_armor();
    memset(&g_romfs, 0, sizeof g_romfs);
}

static bool armor_available(const RtRomfsBuild *fs, const SwmpArmorAsset *armor) {
    char model[80], pack[80];
    snprintf(pack, sizeof pack, "Actor/Pack/%s.sbactorpack", armor->actor);
    if (fs->modded(pack) || fs->exists(pack)) return false;
    snprintf(model, sizeof model, "Model/%s.sbfres", armor->folder);
    // The default hair and clothing load from the native shared TitleBG archive.
    return !strcmp(armor->folder, "Armor_Default") || fs->modded(model) || fs->exists(model);
}

static bool gear_available(const RtRomfsBuild *fs, const char *source, const char *alias) {
    return !fs->modded(source) && !fs->modded(alias) && !fs->exists(alias);
}

// An animation for the proxy made from the game's own, packed like it (the game holds these to their size)
static uint8_t *made_animation(const RtRomfsBuild *fs, const char *stock_path,
                               uint8_t *(*make)(const uint8_t *, size_t, size_t *), size_t *size) {
    size_t stock_size = 0, raw_size = 0;
    uint8_t *stock = fs->read(stock_path, &stock_size);
    uint8_t *raw = make(stock, stock_size, &raw_size);
    uint8_t *packed = raw ? fs->yaz0_like(raw, raw_size, stock, size) : NULL;
    free(raw);
    free(stock);
    return packed;
}

void swmp_romfs_build(const RtRomfsBuild *fs) {
    if (!g_site.mp_presence_move || strcmp(fs->game_version, "1.9.0")) return;
    if (fs->modded(SWMP_ACTOR_INFO) || fs->modded(SWMP_PROXY_TEMPLATE) || fs->modded(SWMP_PROXY_PACK) ||
        fs->exists(SWMP_PROXY_PACK) || !fs->exists(SWMP_ACTOR_INFO)) return;

    unsigned gear_mask = 0;
    for (unsigned i = 1; i < SWMP_VISUAL_ASSET_COUNT; i++) {
        const SwmpGearAsset *asset = &swmp_gear_assets[i];
        if ((!asset->bundle && !g_site.player_equipment) || fs->modded(asset->pack) || fs->exists(asset->pack) ||
            fs->modded(asset->bundle ? asset->bundle : asset->template_pack)) continue;
        gear_mask |= 1u << i;
    }
    bool animation_taken = fs->modded(SWMP_PROXY_ANIMATION_FILE) || fs->exists(SWMP_PROXY_ANIMATION_FILE);
    bool horse_taken = fs->modded(SWMP_PROXY_HORSE_ANIMATION_FILE) || fs->exists(SWMP_PROXY_HORSE_ANIMATION_FILE);
    bool shrine_taken = fs->modded(SWMP_SHRINE_EXIT_ANIMATION_FILE) || fs->exists(SWMP_SHRINE_EXIT_ANIMATION_FILE);
    bool camp_taken = fs->modded(SWMP_CAMP_ANIMATION_FILE) || fs->exists(SWMP_CAMP_ANIMATION_FILE);

    size_t template_size = 0, raw_size = 0, animation_size = 0;
    uint8_t *animation = NULL;
    if (g_site.mp_anim_play && !animation_taken && !fs->modded(SWMP_PLAYER_ANIMATION_FILE)) {
        animation = made_animation(fs, SWMP_PLAYER_ANIMATION_FILE, swmp_proxy_animation, &animation_size);
        if (!animation) LOG("[multiplayer] in-place locomotion resources unavailable\n");
    }
    size_t pack_size = 0, info_size = 0, stock_info_size = 0, shrine_size = 0, camp_size = 0;
    // The event normally loads this animation only for the player leaving the shrine.
    uint8_t *shrine_animation = !shrine_taken && g_site.mp_anim_play ?
        fs->read_member("Pack/TitleBG.pack", "Model/Demo008_3.sbfres", &shrine_size) : NULL;
    bool shrine_exit = shrine_animation != NULL;
    uint8_t *camp_animation = !camp_taken && g_site.mp_anim_play ?
        fs->read_member("Pack/TitleBG.pack", "Model/Demo007_1.sbfres", &camp_size) : NULL;
    bool campfire = camp_animation != NULL;
    uint8_t *stock = fs->read(SWMP_PROXY_TEMPLATE, &template_size);
    size_t target_size = 0;
    uint8_t *target = fs->modded(SWMP_PROXY_TARGET_TEMPLATE) ? NULL : fs->read(SWMP_PROXY_TARGET_TEMPLATE, &target_size);
    bool interactable;
    uint8_t *raw = swmp_proxy_pack(stock, template_size, target, target_size,
        animation != NULL, shrine_exit, campfire, &interactable, &raw_size);
    free(target);
    // The SFAT node count. Watch it as states are added (see animated_proxy_pack).
    if (raw && raw_size >= 0x1c) LOG("[multiplayer] remote Link pack: %u files\n", raw[0x1a] | raw[0x1b] << 8u);
    uint8_t *pack = fs->yaz0(raw, raw_size, &pack_size);
    size_t horse_size = 0;
    uint8_t *horse_animation = NULL;
    if (pack && g_site.mp_anim_play && !horse_taken && (gear_mask & (1u << SWMP_HORSE_ASSET)))
        horse_animation = made_animation(fs, SWMP_STOCK_HORSE_ANIMATION, swmp_horse_animation, &horse_size);
    if (!horse_animation) gear_mask &= ~(1u << SWMP_HORSE_ASSET);
    size_t gear_size[SWMP_VISUAL_ASSET_COUNT] = {0};
    for (unsigned i = 1; pack && i < SWMP_VISUAL_ASSET_COUNT; i++) {
        if (!(gear_mask & (1u << i))) continue;
        const SwmpGearAsset *asset = &swmp_gear_assets[i];
        size_t size = 0;
        uint8_t *gear = asset->bundle ? fs->read_member(asset->bundle, asset->template_pack, &size) :
            fs->read(asset->template_pack, &size);
        raw = swmp_gear_pack(asset, stock, template_size, gear, size, &raw_size);
        g_romfs.gear[i] = fs->yaz0(raw, raw_size, &gear_size[i]);
        if (!g_romfs.gear[i]) gear_mask &= ~(1u << i);
        free(gear);
    }
    uint8_t *stock_info = pack ? fs->read(SWMP_ACTOR_INFO, &stock_info_size) : NULL;
    unsigned equipment_ready = 0, items_ready = 0;
    size_t equipment_size[SWMP_MAX_GEAR_MODELS] = {0};
    if (stock_info && g_site.player_equipment && swmp_gear_catalog(stock_info, stock_info_size, &g_romfs.equipment)) {
        for (unsigned i = 0; i < g_romfs.equipment.count; i++) {
            SwmpGearModel *asset = &g_romfs.equipment.models[i];
            char source[80], alias[80];
            snprintf(source, sizeof source, "Actor/Pack/%s.sbactorpack", asset->name);
            snprintf(alias, sizeof alias, "Actor/Pack/%s.sbactorpack", asset->actor);
            if (!gear_available(fs, source, alias)) continue;
            size_t size = 0;
            uint8_t *gear = fs->read(source, &size);
            if (!gear && asset->id > UINT16_MAX) gear = fs->read_member("Pack/TitleBG.pack", source, &size);
            raw = swmp_gear_model_pack(asset, stock, template_size, gear, size, &raw_size);
            g_romfs.equipment_packs[i] = fs->yaz0(raw, raw_size, &equipment_size[i]);
            free(gear);
            asset->ready = g_romfs.equipment_packs[i] != NULL;
            if (asset->ready && asset->id <= UINT16_MAX) equipment_ready++;
            if (asset->ready && asset->id > UINT16_MAX) items_ready++;
        }
    }
    size_t armor_size[SWMP_MAX_ARMOR_MODELS] = {0};
    if (stock_info && g_site.mp_anim_play && swmp_armor_catalog(stock_info, stock_info_size, &g_romfs.armor)) {
        for (unsigned i = 0; i < g_romfs.armor.model_count; i++) {
            SwmpArmorAsset *armor = &g_romfs.armor.models[i];
            if (!armor_available(fs, armor)) continue;
            char native_path[96];
            snprintf(native_path, sizeof native_path, "Actor/Pack/%s.sbactorpack", armor->native);
            size_t native_size = 0;
            uint8_t *native = fs->modded(native_path) ? NULL : fs->read(native_path, &native_size);
            // The default hair and clothing are in the shared TitleBG archive.
            if (!native && !strcmp(armor->folder, "Armor_Default"))
                native = fs->read_member("Pack/TitleBG.pack", native_path, &native_size);
            raw = swmp_armor_pack(armor, stock, template_size, native, native_size, animation != NULL,
                                  shrine_exit, campfire, &raw_size);
            free(native);
            g_romfs.armor_packs[i] = fs->yaz0(raw, raw_size, &armor_size[i]);
            armor->ready = g_romfs.armor_packs[i] != NULL;
        }
    }
    free(stock);
    raw = swmp_proxy_actor_info(stock_info, stock_info_size, gear_mask, interactable, &g_romfs.equipment,
                                &g_romfs.armor, &raw_size);
    if (!raw && g_romfs.equipment.count) {
        discard_equipment();
        equipment_ready = items_ready = 0;
        raw = swmp_proxy_actor_info(stock_info, stock_info_size, gear_mask, interactable, NULL, &g_romfs.armor, &raw_size);
    }
    if (!raw && g_romfs.armor.model_count) {
        discard_armor();
        raw = swmp_proxy_actor_info(stock_info, stock_info_size, gear_mask, interactable, NULL, NULL, &raw_size);
    }
    if (!raw && gear_mask) {
        for (unsigned i = 1; i < SWMP_VISUAL_ASSET_COUNT; i++) {
            free(g_romfs.gear[i]);
            g_romfs.gear[i] = NULL;
        }
        gear_mask = 0;
        raw = swmp_proxy_actor_info(stock_info, stock_info_size, 0, interactable, NULL, NULL, &raw_size);
    }
    free(stock_info);
    uint8_t *actor_info = fs->yaz0(raw, raw_size, &info_size);
    if (!actor_info || !pack || !fs->replace(SWMP_ACTOR_INFO, actor_info, info_size)) {
        free(actor_info);
        free(pack);
        free(animation);
        free(horse_animation);
        free(shrine_animation);
        free(camp_animation);
        for (unsigned i = 1; i < SWMP_VISUAL_ASSET_COUNT; i++) free(g_romfs.gear[i]), g_romfs.gear[i] = NULL;
        discard_equipment();
        discard_armor();
        LOG("[multiplayer] remote Link resources unavailable, using NPC placeholders\n");
        return;
    }
    g_romfs.actor_info = actor_info;
    g_romfs.proxy_pack = pack;
    g_romfs.animation = animation;
    g_romfs.horse_animation = horse_animation;
    g_romfs.shrine_animation = shrine_animation;
    g_romfs.camp_animation = camp_animation;
    fs->add(SWMP_PROXY_PACK, pack, pack_size);
    if (animation) fs->add(SWMP_PROXY_ANIMATION_FILE, animation, animation_size);
    if (horse_animation) fs->add(SWMP_PROXY_HORSE_ANIMATION_FILE, horse_animation, horse_size);
    if (shrine_animation) fs->add(SWMP_SHRINE_EXIT_ANIMATION_FILE, shrine_animation, shrine_size);
    if (camp_animation) fs->add(SWMP_CAMP_ANIMATION_FILE, camp_animation, camp_size);
    unsigned gear_added = 0;
    for (unsigned i = 1; i < SWMP_VISUAL_ASSET_COUNT; i++)
        if (g_romfs.gear[i] && fs->add(swmp_gear_assets[i].pack, g_romfs.gear[i], gear_size[i])) gear_added |= 1u << i;
    for (unsigned i = 0; i < g_romfs.equipment.count; i++) {
        SwmpGearModel *asset = &g_romfs.equipment.models[i];
        char path[80];
        snprintf(path, sizeof path, "Actor/Pack/%s.sbactorpack", asset->actor);
        if (asset->ready) asset->ready = fs->add(path, g_romfs.equipment_packs[i], equipment_size[i]);
    }
    for (unsigned i = 0; i < g_romfs.armor.model_count; i++) {
        SwmpArmorAsset *armor = &g_romfs.armor.models[i];
        char path[80];
        snprintf(path, sizeof path, "Actor/Pack/%s.sbactorpack", armor->actor);
        if (armor->ready) armor->ready = fs->add(path, g_romfs.armor_packs[i], armor_size[i]);
    }
    LOG("[multiplayer] remote Link interaction resources %s\n", interactable ? "ready" : "unavailable");
    LOG("[multiplayer] prepared %u equipment aliases\n", equipment_ready);
    LOG("[multiplayer] prepared %u item aliases\n", items_ready);
    atomic_store(&gear_ready, gear_added);
    atomic_store(&proxy_ready, true);
}
#endif
