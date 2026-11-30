#pragma once

// The runtime's extension points for an optional module built into it (the multiplayer fork: runtime/multiplayer*.c,
// runtime/ui/multiplayer.mm and mods/multiplayer/). Upstream files call the rt_ext_* functions below and know nothing
// of the module. A module fills one RtExt and registers it with RT_EXTENSION. Every callback is optional (NULL: not
// used). Without a registered module each rt_ext_* call does nothing and answers false.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "gamelib.h"
#include "nvn/output_scale.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ImFontAtlas;

// RomFS files a module makes from the player's own game files while the game's RomFS image is indexed
// (runtime/services/fs.c), once per boot, on the thread that opens the image. Paths are RomFS paths
// ("Actor/Pack/X.sbactorpack"). The data passed to add and replace stays the module's: keep it until RT_ON_RESET.
typedef struct RtRomfsBuild {
    const char *game_version;                                             // "1.9.0"
    uint8_t *(*read)(const char *path, size_t *size);                     // the game's own file, malloc'd; NULL: none
    uint8_t *(*read_member)(const char *archive, const char *member, size_t *size);  // a file inside a game SARC
    bool (*exists)(const char *path);                                     // the game's RomFS has this path
    bool (*modded)(const char *path);                                     // an enabled mod layer has this path
    bool (*add)(const char *path, const uint8_t *data, size_t size);      // a new file
    bool (*replace)(const char *path, const uint8_t *data, size_t size);  // served in place of the game's file
    // Yaz0: a literal-only stream (frees raw), or one with back-references and like's header (raw stays the caller's)
    uint8_t *(*yaz0)(uint8_t *raw, size_t raw_size, size_t *size);
    uint8_t *(*yaz0_like)(const uint8_t *raw, size_t raw_size, const uint8_t *like, size_t *size);
} RtRomfsBuild;

// One overlay frame, drawn into the menu's ImGui frame on the presenter thread.
typedef struct RtOverlayFrame {
    const OutScale *output;        // where the game picture is in the window (runtime/nvn/output_scale.h)
    const float *view_projection;   // the world camera, 4x4 column-major (NULL: none this frame)
    float scale;                    // the menu's UI scale
} RtOverlayFrame;

typedef struct RtExt {
    const char *name;
    // Lifecycle. boot: the main thread, once the game library is loaded (runtime/main.c). window_tick: the window
    // thread, each pass of its event loop (about 60 a second). shutdown: the window thread, when the window closes
    // (runtime/nvn/vulkan/device.c).
    void (*boot)(const GameLibTables *tables);
    void (*window_tick)(void);
    void (*shutdown)(void);
    // savagewind.ini: a key the runtime doesn't know (true: the module took it), and the module's own lines
    bool (*setting_load)(const char *key, const char *value);
    void (*settings_save)(FILE *f);
    // RomFS files, see RtRomfsBuild
    void (*romfs_build)(const RtRomfsBuild *fs);
    // Over the game picture. camera: keep this frame's world camera (exec.c). active: draw even while the F1 menu
    // is closed. draw: inside the menu's ImGui frame, under the menu.
    bool (*overlay_camera)(void);
    bool (*overlay_active)(void);
    void (*overlay_draw)(const RtOverlayFrame *frame);
    // Fonts of the game for the overlay: added with game_fonts_add when the menu builds its atlas (wanted changes
    // from false to true: the atlas is built again).
    bool (*fonts_wanted)(void);
    void (*fonts_add)(struct ImFontAtlas *atlas);
    // A page in the F1 menu's sidebar
    const char *page_name;  // (translated with tr)
    const char *page_icon;  // a FontAwesome icon (runtime/ui/ui_theme.h)
    void (*page_draw)(bool in_game);
    // The game thread: the module sets the weather now, so the Weather setting (runtime/weather.c) steps aside
    bool (*weather_owned)(void);
} RtExt;

void rt_ext_register(const RtExt *ext);

#define RT_EXTENSION(var)                                                         \
    static const RtExt var;                                                       \
    __attribute__((constructor)) static void var##_register(void) { rt_ext_register(&var); } \
    static const RtExt var

// What upstream files call
void rt_ext_boot(const GameLibTables *tables);
void rt_ext_window_tick(void);
void rt_ext_shutdown(void);
bool rt_ext_setting_load(const char *key, const char *value);
void rt_ext_settings_save(FILE *f);
void rt_ext_romfs_build(const RtRomfsBuild *fs);
bool rt_ext_overlay_camera(void);
bool rt_ext_overlay_active(void);
void rt_ext_overlay_draw(const RtOverlayFrame *frame);
bool rt_ext_fonts_wanted(void);
void rt_ext_fonts_add(struct ImFontAtlas *atlas);
int rt_ext_page_count(void);
const RtExt *rt_ext_page(int index);  // the index-th module with a page
bool rt_ext_weather_owned(void);

#ifdef __cplusplus
}
#endif
