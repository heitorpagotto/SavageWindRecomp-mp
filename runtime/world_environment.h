#pragma once

#include <stdbool.h>
#include <stdint.h>

// TimeMgr's clock, 0..360 units per day. Sync eases toward the target over a game step in seconds.
bool world_time_read(float *tod);
void world_time_sync(float target, float step);

// The world manager uses 0..8 for weather and 255 when no type is available.
struct Cpu;
uint8_t world_weather_read(const struct Cpu *cpu);
void world_weather_forecast(uint8_t *forecast);  // (runtime/multiplayer_weather.c)
