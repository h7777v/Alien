#pragma once

#include "export.h"

#include <cstdint>

EXPORT void terrain_init(int seed, uint64_t craterDifficulty, float bias);
void generate_chunk(int32_t cx, int32_t cz, int detail, float* heightmap);
void triangulate_chunk(float* heightmap, int detail, triangle_light_t* chunk);
void compute_lighting(float* heightmap, int detail, uint8_t* brightness);