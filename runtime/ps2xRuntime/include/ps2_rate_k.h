#pragma once

#include <atomic>
#include <cstdint>

// The frame-rate factor k (game updates per 30 FPS frame) for conditional patches with per-k values (recompiler config
// `k = [...]`): defined in ps2_runtime.cpp, set by the game layer (kamite::game::rate::setK); 1 at 30 FPS, 2 at 60.
// Included only by the generated files that read it (and the game layer), so ps2_runtime.h stays as every file has it.
extern std::atomic<uint32_t> g_ps2xRateK;
