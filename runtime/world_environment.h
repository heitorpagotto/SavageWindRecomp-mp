#pragma once

#include <stdbool.h>
#include <stdint.h>

// TimeMgr's clock, 0..360 units per day. Sync eases toward the target over a game step in seconds.
bool world_time_read(float *tod);
void world_time_sync(float target, float step);
// TimeMgr's Blood Moon timer in game-time units. A client follows the host's, but stays below due around its own
// midnight: the host's Blood Moon starts the client's.
bool world_blood_moon_read(float *timer);
void world_blood_moon_follow(float host);

// The world manager uses 0..8 for weather and 255 when no type is available.
struct Cpu;
uint8_t world_weather_read(const struct Cpu *cpu);
void world_weather_forecast(uint8_t *forecast);  // (runtime/multiplayer_weather.c)
