#include "export.h"
#include "triangles.h"
#include "terrain.h"
#include "lighting.h"
#include "pos.h"

#include "cpu.h"

#include <cstdint>
#include <vector>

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
    triangle_light_t* triangles;
    uint64_t triangle_count;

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

triangle_t* transformed = nullptr;

extern "C" void framebuffer_clear(uint32_t color);
extern "C" void Zbuffer_clear();

extern "C" void camera_update();
extern "C" triangle_t transform_triangle(triangle_t triangle);
extern "C" int project_triangle(triangle_t triangle, triangle2_t output[2]);

extern "C" void rasterize_triangle_scanline(triangle2_t triangle, uint32_t color);

extern "C" uint32_t* framebuffer_get_pixels();

extern "C" void transform_triangles_avx2_strided(const void* input, size_t stride, triangle_t* output, size_t count, float offset_x, float offset_z);

extern "C" void move_plane();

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
            if(terrain_chunks[i][j].triangles == nullptr){
                terrain_chunks[i][j].triangles = new triangle_light_t[524288];
            }

            if(terrain_chunks[i][j].triangle_count == 0){
                generate_chunk(
                    terrain_chunks[i][j].chunk_x,
                    terrain_chunks[i][j].chunk_z,
                    2,
                    heightmap_buffer
                );

                triangulate_chunk(
                    heightmap_buffer,
                    2,
                    terrain_chunks[i][j].triangles
                );
            }

            terrain_chunks[i][j].triangle_count = 522242;
        }
    }

    triangle2_t projected[2];
    triangle_t triangle;

    uint64_t count = terrain_chunks[1][1].triangle_count;

    if(cpu_features.avx2){
        if(transformed == nullptr){
            transformed = new triangle_t[terrain_chunks[1][1].triangle_count];
        }

        for(int x = 0; x < 3; x++){
            for(int z = 0; z < 3; z++){
                transform_triangles_avx2_strided(
                    terrain_chunks[x][z].triangles,
                    sizeof(triangle_light_t),
                    transformed,
                    terrain_chunks[x][z].triangle_count, 
                    terrain_chunks[x][z].chunk_x * 1024.0f, 
                    terrain_chunks[x][z].chunk_z * 1024.0f
                );

                for(uint64_t i = 0; i < count; i++){
                    triangle_light_t& triangle_l = terrain_chunks[x][z].triangles[i];

                    triangle = transformed[i];

                    if(is_backface(triangle))continue;

                    int projected_count = project_triangle(triangle, projected);

                    for(int j = 0; j < projected_count; j++){
                        rasterize_triangle_scanline(
                            projected[j],
                            apply_brightness(0xFF77736C, triangle_l.brightness)
                        );
                    }
                }
            }
        }
    }else{
        for(int x = 0; x < 3; x++){
            for(int z = 0; z < 3; z++){
                for(uint64_t i = 0; i < count; i++){
                    triangle_light_t& triangle_l = terrain_chunks[x][z].triangles[i];

                    triangle = triangle_l.triangle;

                    float offset_x = terrain_chunks[x][z].chunk_x * 1024.0f;
                    float offset_z = terrain_chunks[x][z].chunk_z * 1024.0f;

                    triangle.a.x += offset_x;
                    triangle.b.x += offset_x;
                    triangle.c.x += offset_x;

                    triangle.a.z += offset_z;
                    triangle.b.z += offset_z;
                    triangle.c.z += offset_z;

                    triangle = transform_triangle(triangle);

                    if(is_backface(triangle))continue;

                    int projected_count = project_triangle(triangle, projected);

                    for(int j = 0; j < projected_count; j++){
                        rasterize_triangle_scanline(
                            projected[j],
                            apply_brightness(0xFF77736C, triangle_l.brightness)
                        );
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

            terrain_chunks[z][2].chunk_x = player_chunk_x + 1;
            terrain_chunks[z][2].triangle_count = 0;
        }
    }
    // Move negative X
    while(terrain_chunks[1][1].chunk_x > player_chunk_x){
        for(int z = 0; z < 3; z++){
            chunks_data temp = terrain_chunks[z][2];

            terrain_chunks[z][2] = terrain_chunks[z][1];
            terrain_chunks[z][1] = terrain_chunks[z][0];
            terrain_chunks[z][0] = temp;

            terrain_chunks[z][0].chunk_x = player_chunk_x - 1;
            terrain_chunks[z][0].triangle_count = 0;
        }
    }
    // Move positive Z
    while(terrain_chunks[1][1].chunk_z < player_chunk_z){
        for(int x = 0; x < 3; x++){
            chunks_data temp = terrain_chunks[0][x];

            terrain_chunks[0][x] = terrain_chunks[1][x];
            terrain_chunks[1][x] = terrain_chunks[2][x];
            terrain_chunks[2][x] = temp;

            terrain_chunks[2][x].chunk_z = player_chunk_z + 1;
            terrain_chunks[2][x].triangle_count = 0;
        }
    }
    // Move negative Z
    while(terrain_chunks[1][1].chunk_z > player_chunk_z){
        for(int x = 0; x < 3; x++){
            chunks_data temp = terrain_chunks[2][x];

            terrain_chunks[2][x] = terrain_chunks[1][x];
            terrain_chunks[1][x] = terrain_chunks[0][x];
            terrain_chunks[0][x] = temp;

            terrain_chunks[0][x].chunk_z = player_chunk_z - 1;
            terrain_chunks[0][x].triangle_count = 0;
        }
    }

    for(int z = 0; z < 3; z++){
        for(int x = 0; x < 3; x++){
            terrain_chunks[z][x].chunk_x = player_chunk_x + x - 1;
            terrain_chunks[z][x].chunk_z = player_chunk_z + z - 1;
        }
    }
}