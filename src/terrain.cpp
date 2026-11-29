#include <algorithm>
#include <cmath>
#include <cstdint>
#include "triangles.h"
#include "terrain.h"

#include "lighting.h"
#include "sun.h"

#include "FastNoiseLite.h"

FastNoiseLite noise;
uint64_t craterDifficulty_;
int seed_;
float bias_;

void terrain_init(int seed, uint64_t craterDifficulty, float bias){
    craterDifficulty_ = craterDifficulty;
    seed_ = seed;
    bias_ = bias;

    noise.SetSeed(seed);
    noise.SetNoiseType(FastNoiseLite::NoiseType_Perlin);

    noise.SetFrequency(0.002f);

    noise.SetFractalType(FastNoiseLite::FractalType_FBm);
    noise.SetFractalOctaves(5);
    noise.SetFractalLacunarity(2.0f);
    noise.SetFractalGain(0.5f);
}

static inline float terrain_height(float x, float z){
    float large = noise.GetNoise(x * 0.25f, z * 0.25f);
    float medium = noise.GetNoise(x, z);
    float detail = noise.GetNoise(x * 4.0f, z * 4.0f);
    float fine = noise.GetNoise(x * 16.0f, z * 16.0f);

    return large * 50.0f + medium * 10.0f + detail * 6.4f + fine * 2.4f;
}

//Hash function

static inline uint64_t mix64(uint64_t x){
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static inline uint64_t hash2(int x, int z, uint64_t seed){
    return mix64(mix64(seed ^ (uint32_t)x) ^ (uint32_t)z);
}

static inline float normalise(uint64_t h){
    return static_cast<float>(h >> 40) * 5.9604645e-8f;
}

static inline float biasFunction(float x, float bias){
    float k = std::pow(1.0f - bias, 3.0f);
    return (x * k) / (x * k - x + 1.0f);
}

//Craters and stuff

static inline float SmoothMin(float a, float b, float k){
    float h = std::max(k - std::abs(a - b), 0.0f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}

static inline float CavityShape(float x, float depth){
    return x * x - depth;
}

static inline float RimShape(float x, float rimWidth, float rimSteepness){
    if(x >= 1.0f + rimWidth)return 0.0f;

    x = std::abs(x) - 1 - rimWidth;
    return rimSteepness * x * x;
}

static inline float CraterShape(float x, float rimWidth, float rimSteepness, float floorHeight, float depth, float smoothness){
    float cavity = CavityShape(x, depth);
    float rim = RimShape(x, rimWidth, rimSteepness);

    float shape = SmoothMin(cavity, rim, smoothness);

    return -SmoothMin(-shape, -floorHeight, smoothness);
}

void generate_chunk(int32_t cx, int32_t cz, int detail, float* heightmap){
    if(detail == 0){
        int64_t origin_x = 2048LL * cx;
        int64_t origin_z = 2048LL * cz;

        for(uint32_t z = 0; z < 2048; z++){
            for(uint32_t x = 0; x < 2048; x++){
                int64_t wx = origin_x + x;
                int64_t wz = origin_z + z;

                heightmap[(size_t)z * 2048 + x] =
                    terrain_height(wx * 0.5f, wz * 0.5f);
            }
        }
    }else if(detail == 1){
        int64_t origin_x = 1024LL * cx;
        int64_t origin_z = 1024LL * cz;

        for(uint32_t z = 0; z < 1024; z++){
            for(uint32_t x = 0; x < 1024; x++){
                int64_t wx = origin_x + x;
                int64_t wz = origin_z + z;

                heightmap[(size_t)z * 1024 + x] =
                    terrain_height((float)wx, (float)wz);
            }
        }
    }else if(detail == 2){
        constexpr uint32_t resolution = 513;

        int64_t origin_x = 1024LL * cx;
        int64_t origin_z = 1024LL * cz;

        for(uint32_t z = 0; z < resolution; z++){
            for(uint32_t x = 0; x < resolution; x++){
                int64_t wx = origin_x + (int64_t)x * 2;
                int64_t wz = origin_z + (int64_t)z * 2;

                heightmap[(size_t)z * resolution + x] =
                    terrain_height((float)wx, (float)wz);
            }
        }
    }

    int64_t border = 288;
    uint32_t resolution = detail == 2 ? 513u : (2048u >> detail);

    for(int64_t x = 2048LL * cx - border; x < 2048LL * cx + 2048 + border; x++){
        for(int64_t z = 2048LL * cz - border; z < 2048LL * cz + 2048 + border; z++){
            if(hash2(static_cast<int>(x), static_cast<int>(z), seed_) < craterDifficulty_){
                float u = biasFunction(normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 1)), bias_);
                float radius = 6.0f + 90.0f * biasFunction(normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 1)), bias_);
                float depth = radius * (0.15f + 0.15f * normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 2))) * (1.0f - 0.40f * u);
                float rim_width = 0.15f + 0.25f * normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 3));
                float rim_steepness = 2.0f + 3.0f * normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 4));
                float floor_height = -0.8f + 0.2f * normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 5)) + 0.2f * u;
                float smoothness = 0.15f + 0.2f * normalise(hash2(static_cast<int>(x), static_cast<int>(z), seed_ + 6));

                int64_t reach = static_cast<int64_t>(std::ceil(radius * (1.0f + rim_width) * 2.0f));

                int64_t stride = 1LL << detail;
                int64_t min_i = std::max<int64_t>(0, (x - reach - 2048LL * cx + stride - 1) >> detail);
                int64_t max_i = std::min<int64_t>(resolution - 1, (x + reach - 2048LL * cx) >> detail);
                int64_t min_j = std::max<int64_t>(0, (z - reach - 2048LL * cz + stride - 1) >> detail);
                int64_t max_j = std::min<int64_t>(resolution - 1, (z + reach - 2048LL * cz) >> detail);

                for(int64_t i = min_i; i <= max_i; i++){
                    for(int64_t j = min_j; j <= max_j; j++){
                        float dx = static_cast<float>(2048LL * cx + i * stride - x) * 0.5f;
                        float dz = static_cast<float>(2048LL * cz + j * stride - z) * 0.5f;
                        float r = std::sqrt(dx * dx + dz * dz) / radius;

                        if(r < 1.0f + rim_width){
                            heightmap[j*resolution + i] += depth * CraterShape(
                                r,
                                rim_width,
                                rim_steepness,
                                floor_height,
                                1.0f,
                                smoothness
                            );
                        }
                    }
                }
            }
        }
    }
}

void triangulate_chunk(float* heightmap, int detail, triangle_light_t* chunk){
    uint32_t resolution = detail == 2 ? 513u : (2048u >> detail);
    float spacing = detail == 2 ? 2.0f : (0.5f * (1 << detail));
    uint64_t index = 0;

    for(uint32_t z = 0; z < resolution - 1; z++){
        for(uint32_t x = 0; x < resolution - 1; x++){
            uint32_t a = z * resolution + x;
            uint32_t b = a + 1;
            uint32_t c = a + resolution;
            uint32_t d = c + 1;

            vertex_t va = {x * spacing, heightmap[a], z * spacing};
            vertex_t vb = {(x + 1) * spacing, heightmap[b], z * spacing};
            vertex_t vc = {x * spacing, heightmap[c], (z + 1) * spacing};
            vertex_t vd = {(x + 1) * spacing, heightmap[d], (z + 1) * spacing};

            vertex_t normal1 = calculate_normal(va, vc, vb);
            vertex_t normal2 = calculate_normal(vb, vc, vd);

            uint8_t brightness1 = calculate_brightness(normal1, sun_direction);
            uint8_t brightness2 = calculate_brightness(normal2, sun_direction);

            chunk[index++] = {
                {va, vc, vb},
                brightness1
            };

            chunk[index++] = {
                {vb, vc, vd},
                brightness2
            };
        }
    }
}

void compute_lighting(float* heightmap, int detail, uint8_t* brightness){
    uint32_t resolution = detail == 2 ? 513u : (2048u >> detail);
    float spacing = detail == 2 ? 2.0f : (0.5f * (1 << detail));

    uint64_t index = 0;

    for(uint32_t z = 0; z < resolution - 1; z++){
        for(uint32_t x = 0; x < resolution - 1; x++){
            uint32_t a = z * resolution + x;
            uint32_t b = a + 1;
            uint32_t c = a + resolution;
            uint32_t d = c + 1;

            vertex_t va = {x * spacing, heightmap[a], z * spacing};
            vertex_t vb = {(x + 1) * spacing, heightmap[b], z * spacing};
            vertex_t vc = {x * spacing, heightmap[c], (z + 1) * spacing};
            vertex_t vd = {(x + 1) * spacing, heightmap[d], (z + 1) * spacing};

            vertex_t normal1 = calculate_normal(va, vc, vb);
            vertex_t normal2 = calculate_normal(vb, vc, vd);

            brightness[index++] = calculate_brightness(normal1, sun_direction);
            brightness[index++] = calculate_brightness(normal2, sun_direction);
        }
    }
}