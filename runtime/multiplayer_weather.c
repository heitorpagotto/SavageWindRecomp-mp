// Multiplayer's weather: the host's effective weather and forecast, given to the client's game through the game's own
// getters (tools/patches.py mp_weather_*) while the client's local weather is free: no scripted, regional or cutscene
// weather. The Weather setting (runtime/weather.c) steps aside meanwhile (runtime/ext.h weather_owned).
#ifdef SW_MULTIPLAYER
#include <stdint.h>
#include <string.h>

#include "framepace.h"
#include "game_sites.h"
#include "hle.h"
#include "multiplayer.h"
#include "settings.h"
#include "world_environment.h"

static uint64_t weather_world(void) {
    uint64_t wm = g_site.world_mgr ? *(uint64_t *)(uintptr_t)g_site.world_mgr : 0;
    return wm && *(uint32_t *)(uintptr_t)(wm + 0x5c0) ? wm : 0;
}

uint8_t world_weather_read(const Cpu *source) {
    uint64_t wm = weather_world();
    if (!wm || !g_site.mp_weather_current || *(volatile uint8_t *)(uintptr_t)(wm + 0x7d6)) return UINT8_MAX;
    Cpu cpu = *source;
    cpu.x[0] = wm;
    guest_call(&cpu, g_site.mp_weather_current);
    uint32_t type = (uint32_t)cpu.x[0];
    return type < WEATHER_COUNT - 3 ? (uint8_t)type : UINT8_MAX;
}

static uint32_t displayed_forecast = UINT32_MAX;

static uint64_t weather_job(uint64_t wm, unsigned offset) {
    if (LD32(wm + 0x5c0) < 4) return 0;
    uint64_t jobs = LD64(wm + 0x5c8);
    return jobs ? LD64(jobs + offset) : 0;
}

void world_weather_forecast(uint8_t *forecast) {
    uint64_t wm = weather_world();
    uint64_t weather = wm && g_site.mp_weather_icon ? weather_job(wm, 0x18) : 0;
    for (unsigned i = 0; i < SWMP_WEATHER_FORECAST_SLOTS; i++) {
        uint8_t type = weather ? LD8(weather + 0x284 + i) : UINT8_MAX;
        forecast[i] = type < SWMP_WEATHER_TYPES ? type : SWMP_WEATHER_UNAVAILABLE;
    }
}

static bool native_weather(const Cpu *source, uint64_t wm, uint64_t weather) {
    // Native requests include repeated weather-tag requests and demo weather.
    // The forecast builder also marks regional, stage, and timed restrictions.
    if (LD8(wm + 0x7d1) < SWMP_WEATHER_TYPES || LD8(wm + 0x7d6) ||
        LD32(wm + 0x798) != UINT32_MAX || LD8(weather + 0x390) >= 3)
        return true;

    // The native Zora predicate also covers the first update after crossing the
    // climate boundary, before the forecast builder has marked the restriction.
    unsigned climate = LD32(wm + 0x780);
    uint64_t environment = climate == 9 && g_site.mp_weather_story ? weather_job(wm, 0x30) : 0;
    if (!environment) return false;
    Cpu cpu = *source;
    cpu.x[0] = environment;
    cpu.x[1] = climate;
    guest_call(&cpu, g_site.mp_weather_story);
    return cpu.x[0] & 1;
}

static bool synced_weather(const Cpu *cpu, uint64_t wm, uint64_t weather, SwmpEnvironment *host) {
    return wm && weather && g_site.mp_weather_current && g_site.mp_weather_icon &&
        swmp_m1_weather(host) && !framepace_in_event() && !framepace_loading_ui() && !native_weather(cpu, wm, weather);
}

// Feed the normal sky and precipitation jobs without writing a native weather request.
int rt_mp_weather_current(Cpu *cpu) {
    uint64_t wm = weather_world();
    SwmpEnvironment host;
    if (wm && cpu->x[0] == wm && synced_weather(cpu, wm, weather_job(wm, 0x18), &host))
        return host.weather;
    return -1;
}

int rt_mp_weather_icon(Cpu *cpu) {
    unsigned slot = (uint32_t)cpu->x[1];
    uint64_t wm = weather_world();
    SwmpEnvironment host;
    if (slot < SWMP_WEATHER_FORECAST_SLOTS && wm && cpu->x[0] == weather_job(wm, 0x18) &&
        synced_weather(cpu, wm, cpu->x[0], &host) && host.forecast[slot] < SWMP_WEATHER_TYPES)
        return host.forecast[slot];
    return -1;
}

void rt_mp_weather_refresh(Cpu *cpu, uint64_t hud) {
    uint32_t forecast = UINT32_MAX;
    uint64_t wm = weather_world();
    uint64_t weather = wm ? weather_job(wm, 0x18) : 0;
    SwmpEnvironment host;
    if (synced_weather(cpu, wm, weather, &host)) {
        // Keep a nibble per host icon. An unavailable icon leaves the native one in use.
        for (unsigned i = 0; i < SWMP_WEATHER_FORECAST_SLOTS; i++) {
            if (host.forecast[i] < SWMP_WEATHER_TYPES) {
                unsigned shift = i * 4;
                forecast = (forecast & ~(15u << shift)) | ((uint32_t)host.forecast[i] << shift);
            }
        }
    }
    if (weather && g_site.mp_weather_render && forecast != displayed_forecast) {
        displayed_forecast = forecast;
        Cpu render = *cpu;
        render.x[0] = hud;
        render.x[1] = 2;  // Update icon frames without restarting the native scroll animation.
        guest_call(&render, g_site.mp_weather_render);
    }
}

RT_ON_RESET(multiplayer_weather_reset) {
    displayed_forecast = UINT32_MAX;
}
#endif
