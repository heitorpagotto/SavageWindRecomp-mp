// The runtime's extension points (runtime/ext.h): a module registers itself before main, and upstream files reach it
// only through these calls.

#include "ext.h"

#define RT_EXT_MAX 4

static const RtExt *g_ext[RT_EXT_MAX];
static int g_next;

void rt_ext_register(const RtExt *ext) {
    if (ext && g_next < RT_EXT_MAX) g_ext[g_next++] = ext;
}

#define EACH(field) for (int i = 0; i < g_next; i++) if (g_ext[i]->field)

void rt_ext_boot(const GameLibTables *tables) { EACH(boot) g_ext[i]->boot(tables); }
void rt_ext_window_tick(void) { EACH(window_tick) g_ext[i]->window_tick(); }
void rt_ext_shutdown(void) { EACH(shutdown) g_ext[i]->shutdown(); }

bool rt_ext_setting_load(const char *key, const char *value) {
    EACH(setting_load) if (g_ext[i]->setting_load(key, value)) return true;
    return false;
}

void rt_ext_settings_save(FILE *f) { EACH(settings_save) g_ext[i]->settings_save(f); }
void rt_ext_romfs_build(const RtRomfsBuild *fs) { EACH(romfs_build) g_ext[i]->romfs_build(fs); }

bool rt_ext_overlay_camera(void) {
    EACH(overlay_camera) if (g_ext[i]->overlay_camera()) return true;
    return false;
}

bool rt_ext_overlay_active(void) {
    EACH(overlay_active) if (g_ext[i]->overlay_active()) return true;
    return false;
}

void rt_ext_overlay_draw(const RtOverlayFrame *frame) { EACH(overlay_draw) g_ext[i]->overlay_draw(frame); }

bool rt_ext_fonts_wanted(void) {
    EACH(fonts_wanted) if (g_ext[i]->fonts_wanted()) return true;
    return false;
}

void rt_ext_fonts_add(struct ImFontAtlas *atlas) {
    for (int i = 0; i < g_next; i++)
        if (g_ext[i]->fonts_add && (!g_ext[i]->fonts_wanted || g_ext[i]->fonts_wanted())) g_ext[i]->fonts_add(atlas);
}

int rt_ext_page_count(void) {
    int n = 0;
    EACH(page_draw) n++;
    return n;
}

const RtExt *rt_ext_page(int index) {
    EACH(page_draw) if (index-- == 0) return g_ext[i];
    return NULL;
}

bool rt_ext_weather_owned(void) {
    EACH(weather_owned) if (g_ext[i]->weather_owned()) return true;
    return false;
}
