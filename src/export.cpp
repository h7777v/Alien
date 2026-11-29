#include "export.h"
#include "triangles.h"
#include "terrain.h"
#include "lighting.h"
#include "pos.h"

#include "cpu.h"

#include <cstdint>
#include <vector>
#include <iostream>

typedef struct {
    float x;
    float y;
    float z;
} vertex2_t;

typedef struct {
    vertex2_t a;
    vertex2_t b;
    vertex2_t c;
} triangle2_t;

typedef struct {
    float* heightmap;
    uint8_t* brightness;
    uint8_t gen;

    int32_t chunk_x;
    int32_t chunk_z;

    int detail;
} chunks_data;

typedef struct {
    position_t position;
    rotation_t rotation;

    float vx;
    float vy;
    float vz;

    float cy;
    float sy;
    float cp;
    float sp;
    float cr;
    float sr;

    float near_plane;
    float focal_length;
} camera_t;

extern "C" camera_t camera;

uint8_t chunks_initialized = 0;

chunks_data terrain_chunks[3][3];

float heightmap_buffer[262144];
std::vector<triangle_s_t> scene;

vertex_t* transformed = nullptr;
vertex2_t* projected_buffer = nullptr;

extern "C" void framebuffer_clear(uint32_t color);
extern "C" void Zbuffer_clear();

extern "C" void camera_update();
extern "C" triangle_t transform_triangle(triangle_t triangle);
extern "C" int project_triangle(triangle_t triangle, triangle2_t output[2]);

extern "C" void rasterize_triangle_scanline(triangle2_t triangle, uint32_t color);

extern "C" uint32_t* framebuffer_get_pixels();

extern "C" void transform_triangles_avx2_strided(const void* input, size_t stride, triangle_t* output, size_t count, float offset_x, float offset_z);

extern "C" void move_plane();

extern "C" void transform_heightmap_avx2(const float* heightmap, vertex_t* output, uint32_t resolution, float spacing, float offset_x, float offset_z);

extern "C" vertex2_t project_vertex(vertex_t vertex);

extern "C" vertex_t transform_vertex(vertex_t v);

static inline int is_backface(triangle_t triangle){
    float ax = triangle.b.x - triangle.a.x;
    float ay = triangle.b.y - triangle.a.y;
    float az = triangle.b.z - triangle.a.z;

    float bx = triangle.c.x - triangle.a.x;
    float by = triangle.c.y - triangle.a.y;
    float bz = triangle.c.z - triangle.a.z;

    float nx = ay * bz - az * by;
    float ny = az * bx - ax * bz;
    float nz = ax * by - ay * bx;

    return nx * triangle.a.x + ny * triangle.a.y + nz * triangle.a.z >= 0.0f;
}

void recenter_chunks(int32_t player_chunk_x, int32_t player_chunk_z);

EXPORT uint32_t* draw_frame(){
    framebuffer_clear(0xFF000000);
    Zbuffer_clear();

    camera_update();

    move_plane();
    
    int32_t player_chunk_x = (int32_t)floorf(camera.position.x / 1024.0f);
    int32_t player_chunk_z = (int32_t)floorf(camera.position.z / 1024.0f);

    if(!chunks_initialized){
        for(int z = 0; z < 3; z++){
            for(int x = 0; x < 3; x++){
                terrain_chunks[z][x].chunk_x = player_chunk_x + x - 1;
                terrain_chunks[z][x].chunk_z = player_chunk_z + z - 1;
            }
        }

        chunks_initialized = true;
    }else if(
        terrain_chunks[1][1].chunk_x != player_chunk_x ||
        terrain_chunks[1][1].chunk_z != player_chunk_z
    ){
        recenter_chunks(player_chunk_x, player_chunk_z);
    }

    for(int i = 0; i < 3; i++){
        for(int j = 0; j < 3; j++){
            if(terrain_chunks[i][j].heightmap == nullptr){
                terrain_chunks[i][j].heightmap = new float[513 * 513];
                terrain_chunks[i][j].brightness = new uint8_t[512 * 512 * 2];
            }

            if(!terrain_chunks[i][j].gen){
                generate_chunk(
                    terrain_chunks[i][j].chunk_x,
                    terrain_chunks[i][j].chunk_z,
                    2,
                    terrain_chunks[i][j].heightmap
                );

                compute_lighting(terrain_chunks[i][j].heightmap, 2, terrain_chunks[i][j].brightness);

                terrain_chunks[i][j].gen = 1;
            }
        }
    }

    triangle2_t projected[2];
    triangle_t triangle;

    uint64_t count = 522242;

    uint32_t resolution = 513;
    float spacing = 2.0f;
    uint64_t vertex_count = (uint64_t)resolution * resolution;
    if(transformed == nullptr){
        transformed = new vertex_t[vertex_count];
    }
    if(projected_buffer == nullptr){
        projected_buffer = new vertex2_t[vertex_count];
    }

    if(cpu_features.avx2){
        for(int chunk_z = 0; chunk_z < 3; chunk_z++){
            for(int chunk_x = 0; chunk_x < 3; chunk_x++){
                chunks_data& chunk = terrain_chunks[chunk_z][chunk_x];

                transform_heightmap_avx2(
                    chunk.heightmap,
                    transformed,
                    resolution,
                    spacing,
                    chunk.chunk_x * 1024.0f,
                    chunk.chunk_z * 1024.0f
                );

                for(uint64_t i = 0; i < vertex_count; i++){
                    if(transformed[i].z >= camera.near_plane){
                        projected_buffer[i] = project_vertex(transformed[i]);
                    }else{
                        projected_buffer[i].x = INFINITY;
                    }
                }

                triangle2_t projected[2];

                for(uint32_t z = 0; z < resolution - 1; z++){
                    for(uint32_t x = 0; x < resolution - 1; x++){
                        uint32_t a = z * resolution + x;
                        uint32_t b = a + 1;
                        uint32_t c = a + resolution;
                        uint32_t d = c + 1;

                        uint64_t brightness_index =
                            2ULL * (z * (resolution - 1) + x);

                        triangle = {
                            transformed[a],
                            transformed[c],
                            transformed[b]
                        };

                        if(!is_backface(triangle)){
                            uint32_t color = apply_brightness(
                                0xFF77736C,
                                chunk.brightness[brightness_index]
                            );

                            if(triangle.a.z >= camera.near_plane &&
                            triangle.b.z >= camera.near_plane &&
                            triangle.c.z >= camera.near_plane){

                                triangle2_t p = {
                                    projected_buffer[a],
                                    projected_buffer[c],
                                    projected_buffer[b]
                                };

                                rasterize_triangle_scanline(p, color);

                            }else{
                                int count = project_triangle(triangle, projected);

                                for(int j = 0; j < count; j++){
                                    rasterize_triangle_scanline(projected[j], color);
                                }
                            }
                        }

                        triangle = {
                            transformed[b],
                            transformed[c],
                            transformed[d]
                        };

                        if(!is_backface(triangle)){
                            uint32_t color = apply_brightness(
                                0xFF77736C,
                                chunk.brightness[brightness_index + 1]
                            );

                            if(triangle.a.z >= camera.near_plane &&
                            triangle.b.z >= camera.near_plane &&
                            triangle.c.z >= camera.near_plane){

                                triangle2_t p = {
                                    projected_buffer[b],
                                    projected_buffer[c],
                                    projected_buffer[d]
                                };

                                rasterize_triangle_scanline(p, color);

                            }else{
                                int count = project_triangle(triangle, projected);

                                for(int j = 0; j < count; j++){
                                    rasterize_triangle_scanline(projected[j], color);
                                }
                            }
                        }
                    }
                }
            }
        }
    }else{
        for(int chunk_z = 0; chunk_z < 3; chunk_z++){
            for(int chunk_x = 0; chunk_x < 3; chunk_x++){
                chunks_data& chunk = terrain_chunks[chunk_z][chunk_x];

                float offset_x = chunk.chunk_x * 1024.0f;
                float offset_z = chunk.chunk_z * 1024.0f;

                for(uint32_t z = 0; z < resolution; z++){
                    for(uint32_t x = 0; x < resolution; x++){
                        uint64_t index = (uint64_t)z * resolution + x;

                        vertex_t vertex = {
                            x * spacing + offset_x,
                            chunk.heightmap[index],
                            z * spacing + offset_z
                        };

                        transformed[index] = transform_vertex(vertex);
                    }
                }

                for(uint64_t i = 0; i < vertex_count; i++){
                    if(transformed[i].z >= camera.near_plane){
                        projected_buffer[i] = project_vertex(transformed[i]);
                    }else{
                        projected_buffer[i].x = INFINITY;
                    }
                }

                triangle2_t projected[2];

                for(uint32_t z = 0; z < resolution - 1; z++){
                    for(uint32_t x = 0; x < resolution - 1; x++){
                        uint32_t a = z * resolution + x;
                        uint32_t b = a + 1;
                        uint32_t c = a + resolution;
                        uint32_t d = c + 1;

                        uint64_t brightness_index =
                            2ULL * (z * (resolution - 1) + x);

                        triangle = {
                            transformed[a],
                            transformed[c],
                            transformed[b]
                        };

                        if(!is_backface(triangle)){
                            uint32_t color = apply_brightness(
                                0xFF77736C,
                                chunk.brightness[brightness_index]
                            );

                            if(
                                triangle.a.z >= camera.near_plane &&
                                triangle.b.z >= camera.near_plane &&
                                triangle.c.z >= camera.near_plane
                            ){
                                triangle2_t p = {
                                    projected_buffer[a],
                                    projected_buffer[c],
                                    projected_buffer[b]
                                };

                                rasterize_triangle_scanline(p, color);
                            }else{
                                int count = project_triangle(triangle, projected);

                                for(int j = 0; j < count; j++){
                                    rasterize_triangle_scanline(projected[j], color);
                                }
                            }
                        }

                        triangle = {
                            transformed[b],
                            transformed[c],
                            transformed[d]
                        };

                        if(!is_backface(triangle)){
                            uint32_t color = apply_brightness(
                                0xFF77736C,
                                chunk.brightness[brightness_index + 1]
                            );

                            if(
                                triangle.a.z >= camera.near_plane &&
                                triangle.b.z >= camera.near_plane &&
                                triangle.c.z >= camera.near_plane
                            ){
                                triangle2_t p = {
                                    projected_buffer[b],
                                    projected_buffer[c],
                                    projected_buffer[d]
                                };

                                rasterize_triangle_scanline(p, color);
                            }else{
                                int count = project_triangle(triangle, projected);

                                for(int j = 0; j < count; j++){
                                    rasterize_triangle_scanline(projected[j], color);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    for(auto triangle_s : scene){
        triangle = triangle_s.triangle;

        triangle = transform_triangle(triangle);

        int count = project_triangle(triangle, projected);

        for(int i = 0; i < count; i++){
            rasterize_triangle_scanline(projected[i], triangle_s.color);
        }
    }

    return framebuffer_get_pixels();
}

void recenter_chunks(int32_t player_chunk_x, int32_t player_chunk_z){
    // Move positive X
    while(terrain_chunks[1][1].chunk_x < player_chunk_x){
        for(int z = 0; z < 3; z++){
            chunks_data temp = terrain_chunks[z][0];

            terrain_chunks[z][0] = terrain_chunks[z][1];
            terrain_chunks[z][1] = terrain_chunks[z][2];
            terrain_chunks[z][2] = temp;

            terrain_chunks[z][2].chunk_x = terrain_chunks[z][1].chunk_x + 1;

            terrain_chunks[z][2].gen = 0;
        }
    }
    // Move negative X
    while(terrain_chunks[1][1].chunk_x > player_chunk_x){
        for(int z = 0; z < 3; z++){
            chunks_data temp = terrain_chunks[z][2];

            terrain_chunks[z][2] = terrain_chunks[z][1];
            terrain_chunks[z][1] = terrain_chunks[z][0];
            terrain_chunks[z][0] = temp;

            terrain_chunks[z][0].chunk_x =terrain_chunks[z][1].chunk_x - 1;

            terrain_chunks[z][0].gen = 0;
        }
    }
    // Move positive Z
    while(terrain_chunks[1][1].chunk_z < player_chunk_z){
        for(int x = 0; x < 3; x++){
            chunks_data temp = terrain_chunks[0][x];

            terrain_chunks[0][x] = terrain_chunks[1][x];
            terrain_chunks[1][x] = terrain_chunks[2][x];
            terrain_chunks[2][x] = temp;

            terrain_chunks[2][x].chunk_z =terrain_chunks[1][x].chunk_z + 1;

            terrain_chunks[2][x].gen = 0;
        }
    }
    // Move negative Z
    while(terrain_chunks[1][1].chunk_z > player_chunk_z){
        for(int x = 0; x < 3; x++){
            chunks_data temp = terrain_chunks[2][x];

            terrain_chunks[2][x] = terrain_chunks[1][x];
            terrain_chunks[1][x] = terrain_chunks[0][x];
            terrain_chunks[0][x] = temp;

            terrain_chunks[0][x].chunk_z = terrain_chunks[1][x].chunk_z - 1;

            terrain_chunks[0][x].gen = 0;
        }
    }
}