#include "export.h"
#include "triangles.h"
#include "terrain.h"
#include "lighting.h"
#include "pos.h"

#include "mesh.h"
#include "ufo.h"

#include "cpu.h"

#include <cstdint>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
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

uint8_t chunks_initialized = 0;

chunks_data terrain_chunks[3][3];

float heightmap_buffer[262144];

struct terrain_job_t{
    int32_t chunk_x;
    int32_t chunk_z;
    int detail;
};

struct terrain_result_t{
    int32_t chunk_x;
    int32_t chunk_z;
    float* heightmap;
    uint8_t* brightness;
};

class terrain_generation_service{
public:
    terrain_generation_service() : worker(&terrain_generation_service::run, this){}

    ~terrain_generation_service(){
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            jobs.clear();
        }
        condition.notify_one();
        worker.join();

        for(const terrain_result_t& result : completed){
            delete[] result.heightmap;
            delete[] result.brightness;
        }
    }

    void request(int32_t chunk_x, int32_t chunk_z, int detail){
        std::lock_guard<std::mutex> lock(mutex);
        auto key = std::make_pair(chunk_x, chunk_z);
        if(stopping || !in_progress.insert(key).second)return;

        jobs.push_back({chunk_x, chunk_z, detail});
        condition.notify_one();
    }

    std::deque<terrain_result_t> take_completed(){
        std::lock_guard<std::mutex> lock(mutex);
        std::deque<terrain_result_t> results;
        results.swap(completed);
        for(const terrain_result_t& result : results){
            in_progress.erase(std::make_pair(result.chunk_x, result.chunk_z));
        }
        return results;
    }

private:
    void run(){
        for(;;){
            terrain_job_t job;
            {
                std::unique_lock<std::mutex> lock(mutex);
                condition.wait(lock, [this]{ return stopping || !jobs.empty(); });
                if(stopping)return;
                job = jobs.front();
                jobs.pop_front();
            }

            float* heightmap = new float[513 * 513];
            uint8_t* brightness = new uint8_t[512 * 512 * 2];
            generate_chunk(job.chunk_x, job.chunk_z, job.detail, heightmap);
            compute_lighting(heightmap, job.detail, brightness);

            {
                std::lock_guard<std::mutex> lock(mutex);
                completed.push_back({job.chunk_x, job.chunk_z, heightmap, brightness});
            }
        }
    }

    std::mutex mutex;
    std::condition_variable condition;
    std::deque<terrain_job_t> jobs;
    std::deque<terrain_result_t> completed;
    std::set<std::pair<int32_t, int32_t>> in_progress;
    bool stopping = false;
    std::thread worker;
};

terrain_generation_service& get_terrain_generation_service(){
    static terrain_generation_service service;
    return service;
}

const std::vector<triangle_t> bullet_mesh = {
    // Front face (+Z)
    {{-2.5f, -0.5f,  0.5f}, { 2.5f, -0.5f,  0.5f}, { 2.5f,  0.5f,  0.5f}},
    {{-2.5f, -0.5f,  0.5f}, { 2.5f,  0.5f,  0.5f}, {-2.5f,  0.5f,  0.5f}},

    // Back face (-Z)
    {{ 2.5f, -0.5f, -0.5f}, {-2.5f, -0.5f, -0.5f}, {-2.5f,  0.5f, -0.5f}},
    {{ 2.5f, -0.5f, -0.5f}, {-2.5f,  0.5f, -0.5f}, { 2.5f,  0.5f, -0.5f}},

    // Right face (+X)
    {{ 2.5f, -0.5f,  0.5f}, { 2.5f, -0.5f, -0.5f}, { 2.5f,  0.5f, -0.5f}},
    {{ 2.5f, -0.5f,  0.5f}, { 2.5f,  0.5f, -0.5f}, { 2.5f,  0.5f,  0.5f}},

    // Left face (-X)
    {{-2.5f, -0.5f, -0.5f}, {-2.5f, -0.5f,  0.5f}, {-2.5f,  0.5f,  0.5f}},
    {{-2.5f, -0.5f, -0.5f}, {-2.5f,  0.5f,  0.5f}, {-2.5f,  0.5f, -0.5f}},

    // Top face (+Y)
    {{-2.5f,  0.5f,  0.5f}, { 2.5f,  0.5f,  0.5f}, { 2.5f,  0.5f, -0.5f}},
    {{-2.5f,  0.5f,  0.5f}, { 2.5f,  0.5f, -0.5f}, {-2.5f,  0.5f, -0.5f}},

    // Bottom face (-Y)
    {{-2.5f, -0.5f, -0.5f}, { 2.5f, -0.5f, -0.5f}, { 2.5f, -0.5f,  0.5f}},
    {{-2.5f, -0.5f, -0.5f}, { 2.5f, -0.5f,  0.5f}, {-2.5f, -0.5f,  0.5f}}
};

typedef struct{
    bool w;
    bool a;
    bool s;
    bool d;
    bool fire;
} keys_t;

extern "C" keys_t keys;

typedef struct {
    float x, y, z;
    uint32_t color;
} star_t;

std::vector<star_t> stars;

typedef struct {
    uint32_t* buffer;
    int width;
    int height;
} Framebuffer;

extern "C" Framebuffer framebuffer;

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

extern "C" void move_plane(float dt);

extern "C" void transform_heightmap_avx2(const float* heightmap, vertex_t* output, uint32_t resolution, float spacing, float offset_x, float offset_z);

extern "C" vertex2_t project_vertex(vertex_t vertex);

extern "C" vertex_t transform_vertex(vertex_t v);

extern "C" float get_dt();

extern "C" void framebuffer_set_pixel(int x, int y, uint32_t color);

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

EXPORT void init_stars(){
    constexpr uint32_t STAR_COUNT = 700;
    constexpr float GOLDEN_ANGLE = 2.39996323f;

    stars.reserve(STAR_COUNT);

    for(uint32_t i = 0; i < STAR_COUNT; i++){
        float y = 1.0f - 2.0f * ((i + 0.5f) / STAR_COUNT);

        float radius = sqrtf(1.0f - y*y);
        float angle = GOLDEN_ANGLE * i;

        float x = cosf(angle) * radius;
        float z = sinf(angle) * radius;

        uint32_t color = 0xFFBFCFEF;

        if(i % 13 == 0) color = 0xFFFFFFFF;
        else if(i % 7 == 0) color = 0xFF8FAFFF;

        stars.push_back({x, y, z, color});
    }
}

void render_stars(){
    constexpr float STAR_DISTANCE = 10000.0f;
    for(const auto& star : stars){
        float x = star.x;
        float y = star.y;
        float z = star.z;

        float t = camera.cy * x - camera.sy * z;
        z = camera.sy * x + camera.cy * z;
        x = t;

        t = camera.cp * y + camera.sp * z;
        z = -camera.sp * y + camera.cp * z;
        y = t;

        t = camera.cr * x + camera.sr * y;
        y = -camera.sr * x + camera.cr * y;
        x = t;

        vertex_t vertex = {
            x * STAR_DISTANCE,
            y * STAR_DISTANCE,
            z * STAR_DISTANCE
        };

        if(vertex.z < camera.near_plane)continue;

        vertex2_t projected = project_vertex(vertex);

        if(!std::isfinite(projected.x) || !std::isfinite(projected.y))
            continue;

        if(projected.x < 0.0f ||
           projected.x >= framebuffer.width ||
           projected.y < 0.0f ||
           projected.y >= framebuffer.height)
            continue;

        int px = (int)projected.x;
        int py = (int)projected.y;

        framebuffer_set_pixel(px, py, star.color);

        if(star.color == 0xFFFFFFFF){
            if(px + 1 < framebuffer.width)framebuffer_set_pixel(px + 1, py, star.color);

            if(py + 1 < framebuffer.height)framebuffer_set_pixel(px, py + 1, star.color);

            if(px + 1 < framebuffer.width && py + 1 < framebuffer.height)framebuffer_set_pixel(px + 1, py + 1, star.color);
        }
    }
}

EXPORT uint32_t* draw_frame(){
    framebuffer_clear(0xFF000000);
    Zbuffer_clear();

    camera_update();

    render_stars();

    float dt = get_dt();

    position_t previous_position = camera.position;

    move_plane(dt);
    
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

    terrain_generation_service& terrain_service = get_terrain_generation_service();
    std::deque<terrain_result_t> completed = terrain_service.take_completed();
    for(const terrain_result_t& result : completed){
        bool installed = false;
        if(result.heightmap != nullptr && result.brightness != nullptr){
            for(int i = 0; i < 3 && !installed; i++){
                for(int j = 0; j < 3; j++){
                    chunks_data& chunk = terrain_chunks[i][j];
                    if(!chunk.gen && chunk.chunk_x == result.chunk_x && chunk.chunk_z == result.chunk_z){
                        delete[] chunk.heightmap;
                        delete[] chunk.brightness;
                        chunk.heightmap = result.heightmap;
                        chunk.brightness = result.brightness;
                        chunk.gen = 1;
                        installed = true;
                        break;
                    }
                }
            }
        }

        if(!installed){
            delete[] result.heightmap;
            delete[] result.brightness;
        }
    }

    for(int distance = 0; distance <= 2; distance++){
        for(int i = 0; i < 3; i++){
            for(int j = 0; j < 3; j++){
                int dx = j - 1;
                int dz = i - 1;
                int chunk_distance = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);
                chunks_data& chunk = terrain_chunks[i][j];
                if(chunk_distance == distance && !chunk.gen){
                    terrain_service.request(chunk.chunk_x, chunk.chunk_z, 2);
                }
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
                if(!chunk.gen)continue;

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
                if(!chunk.gen)continue;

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

    if(keys.fire){
        static float fire_timer = 0.0f;

        constexpr float FIRE_INTERVAL = 0.15f;
        constexpr float BULLET_SPEED = 250.0f;

        fire_timer += dt;

        float cp = cosf(camera.rotation.pitch);

        float fx = sinf(camera.rotation.yaw) * cp;
        float fy = -sinf(camera.rotation.pitch);
        float fz = cosf(camera.rotation.yaw) * cp;

        while(fire_timer >= FIRE_INTERVAL){
            float age = fire_timer - FIRE_INTERVAL;
            fire_timer -= FIRE_INTERVAL;

            float t = dt > 0.0f ? (dt - age) / dt : 1.0f;

            float px = previous_position.x + (camera.position.x - previous_position.x) * t;

            float py = previous_position.y + (camera.position.y - previous_position.y) * t;

            float pz = previous_position.z + (camera.position.z - previous_position.z) * t;

            float vx = camera.vx + fx * BULLET_SPEED;
            float vy = camera.vy + fy * BULLET_SPEED;
            float vz = camera.vz + fz * BULLET_SPEED;

            float speed = sqrtf(vx*vx + vy*vy + vz*vz);

            if(speed < 0.001f)continue;

            float dx = vx / speed;
            float dy = vy / speed;
            float dz = vz / speed;

            bullets.push_back({
                {
                    px + fx * 3.0f + vx * age,
                    py + fy * 3.0f + vy * age,
                    pz + fz * 3.0f + vz * age
                },
                dx, dy, dz,
                vx, vy, vz,
                0xFF38A5FF
            });
        }
    }

    for(auto it = bullets.begin(); it != bullets.end();){
        bullet_t& bullet = *it;

        bullet.vy -= 9.8 * dt;

        float damping = expf(-0.1 * dt);

        bullet.vx *= damping;
        bullet.vy *= damping;
        bullet.vz *= damping;

        bullet.position.x += bullet.vx * dt;
        bullet.position.y += bullet.vy * dt;
        bullet.position.z += bullet.vz * dt;

        float speed = sqrtf(
            bullet.vx * bullet.vx +
            bullet.vy * bullet.vy +
            bullet.vz * bullet.vz
        );

        if(speed > 0.001f){
            bullet.dx = bullet.vx / speed;
            bullet.dy = bullet.vy / speed;
            bullet.dz = bullet.vz / speed;
        }

        if(bullet.position.y < 0.0f){
            it = bullets.erase(it);
            continue;
        }

        ++it;
    }

    for(const auto& bullet : bullets){
        float fx = bullet.dx;
        float fy = bullet.dy;
        float fz = bullet.dz;

        float rx = 0.0f;
        float ry = 1.0f;
        float rz = 0.0f;

        if(fabsf(fy) > 0.99f){
            rx = 1.0f;
            ry = 0.0f;
        }

        float sx = ry * fz - rz * fy;
        float sy = rz * fx - rx * fz;
        float sz = rx * fy - ry * fx;

        float inv_length = 1.0f / sqrtf(sx*sx + sy*sy + sz*sz);

        sx *= inv_length;
        sy *= inv_length;
        sz *= inv_length;

        float ux = fy * sz - fz * sy;
        float uy = fz * sx - fx * sz;
        float uz = fx * sy - fy * sx;

        for(const auto& mesh_triangle : bullet_mesh){
            triangle_t triangle = mesh_triangle;

            vertex_t* vertices[3] = {
                &triangle.a,
                &triangle.b,
                &triangle.c
            };

            for(int i = 0; i < 3; i++){
                vertex_t& v = *vertices[i];

                float x = v.x;
                float y = v.y;
                float z = v.z;

                v.x = bullet.position.x + fx*x + ux*y + sx*z;
                v.y = bullet.position.y + fy*x + uy*y + sy*z;
                v.z = bullet.position.z + fz*x + uz*y + sz*z;
            }

            triangle = transform_triangle(triangle);

            int count = project_triangle(triangle, projected);

            for(int i = 0; i < count; i++){
                rasterize_triangle_scanline(projected[i], bullet.color);
            }
        }
    }

    ufo_update(dt);

    for(const auto& ufo : ufos){
        float sy = sinf(ufo.rotation_t.yaw);
        float cy = cosf(ufo.rotation_t.yaw);

        float sp = sinf(ufo.rotation_t.pitch);
        float cp = cosf(ufo.rotation_t.pitch);

        float sr = sinf(ufo.rotation_t.roll);
        float cr = cosf(ufo.rotation_t.roll);

        float fx = sy * cp;
        float fy = -sp;
        float fz = cy * cp;

        float ux = sy * sp;
        float uy = cp;
        float uz = cy * sp;

        float sx = -cy;
        float sz = sy;

        float ux_r = ux * cr + sx * sr;
        float uy_r = uy * cr;
        float uz_r = uz * cr + sz * sr;

        float sx_r = -ux * sr + sx * cr;
        float sy_r = -uy * sr;
        float sz_r = -uz * sr + sz * cr;

        std::vector<triangle_s_t> mesh;

        if(ufo.id == 0){
            mesh = ufo_mesh;
        }else if(ufo.id == 1){
            mesh = fighter_mesh;
        }else if(ufo.id == 2){
            mesh = fighter_mesh;
        }

        for(const auto& mesh_triangle : mesh){
            triangle_t triangle = mesh_triangle.triangle;

            vertex_t* vertices[3] = {
                &triangle.a,
                &triangle.b,
                &triangle.c
            };

            for(int i = 0; i < 3; i++){
                vertex_t& v = *vertices[i];

                float x = v.x * ufo.scale;
                float y = v.y * ufo.scale;
                float z = v.z * ufo.scale;

                v.x = ufo.position.x + fx*x + ux_r*y + sx_r*z;
                v.y = ufo.position.y + fy*x + uy_r*y + sy_r*z;
                v.z = ufo.position.z + fz*x + uz_r*y + sz_r*z;
            }

            triangle = transform_triangle(triangle);

            if(is_backface(triangle))continue;

            int count = project_triangle(triangle, projected);

            for(int i = 0; i < count; i++){
                rasterize_triangle_scanline(
                    projected[i],
                    mesh_triangle.color
                );
            }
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