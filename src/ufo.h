#pragma once

#include <vector>
#include <cmath>
#include <iostream>

#include "pos.h"
#include "triangles.h"

#include "export.h"

float distance_squared(position_t a, position_t b){
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    float dz = a.z - b.z;

    return dx*dx + dy*dy + dz*dz;
}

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

    float health;

    float near_plane;
    float focal_length;
} camera_t;

extern "C" camera_t camera;

typedef struct {
    position_t position;

    float dx;
    float dy;
    float dz;

    float vx;
    float vy;
    float vz;

    uint32_t color;
} bullet_t;
std::vector<bullet_t> bullets;

typedef struct {
    position_t position;
    rotation_t rotation_t;

    float vx;
    float vy;
    float vz;

    float fire_timer;

    float scale;

    bool death_started;
    float death_dive_rate;

    uint32_t id;
    uint32_t health;
} ufo_t;
std::vector<ufo_t> ufos;

constexpr uint32_t UFO_TYPE_COUNT = 2;

uint8_t wave = 0;

const uint32_t wave_data[10][UFO_TYPE_COUNT] = {
    {4, 0},
    {4, 2},
    {5, 3},
    {5, 5},
    {6, 6},
    {6, 8},
    {7, 9},
    {7, 11},
    {8, 12},
    {8, 16}
};

bool ufo_hit = false;
bool ufo_dead = false;
bool wave_past = false;

EXPORT float get_health(){
    return camera.health;
}

EXPORT float get_speed(){
    return sqrtf(
        camera.vx * camera.vx +
        camera.vy * camera.vy +
        camera.vz * camera.vz
    );
}

EXPORT uint32_t get_stuff(){
    uint32_t r = 0;
    if(camera.position.y <= 0)r += 1;
    if(ufo_dead)r += 2;
    if(ufo_hit)r += 4;
    if(wave_past)r += 8;

    ufo_hit = false;
    ufo_dead = false;
    wave_past = false;

    return r;
}

void spawn_wave(uint32_t wave_number){
    if(wave_number == 0 || wave_number > 10)return;

    uint32_t counts[UFO_TYPE_COUNT] = {};
    uint32_t spawned[UFO_TYPE_COUNT] = {};

    uint32_t total = 0;

    for(uint32_t i = 0; i < UFO_TYPE_COUNT; i++){
        counts[i] = wave_data[wave_number - 1][i];
        total += counts[i];
    }

    if(total == 0)return;

    constexpr float radius = 2400.0f;
    constexpr float PI = 3.14159265f;

    uint32_t next_type = 0;

    for(uint32_t i = 0; i < total; i++){
        uint32_t type = UFO_TYPE_COUNT;

        for(uint32_t j = 0; j < UFO_TYPE_COUNT; j++){
            uint32_t candidate = (next_type + j) % UFO_TYPE_COUNT;

            if(spawned[candidate] < counts[candidate]){
                type = candidate;
                break;
            }
        }

        if(type == UFO_TYPE_COUNT)break;

        ufo_t ufo = {};

        ufo.id = type;

        if(ufo.id == 0){
            //Flying saucer UFO
            ufo.scale = 10;
            ufo.health = 20;
            ufo.position.y = camera.position.y + 250.0f;

        }else if(ufo.id == 1){
            //Drone UFO
            ufo.scale = 10;
            ufo.health = 10;
            ufo.position.y = fmaxf(
                10.0f,
                camera.position.y - 175.0f
            );

        }

        float angle = 2.0f * PI * (float)i / (float)total;

        ufo.position.x = camera.position.x + cosf(angle) * radius;
        ufo.position.z = camera.position.z + sinf(angle) * radius;

        ufo.fire_timer = 0.0f;

        ufos.push_back(ufo);

        spawned[type]++;
        next_type = (type + 1) % UFO_TYPE_COUNT;
    }
}

void ufo_shoot(ufo_t& ufo, float dt){
    float dx = camera.position.x - ufo.position.x;
    float dy = camera.position.y - ufo.position.y;
    float dz = camera.position.z - ufo.position.z;

    float distance_true = sqrtf(dx*dx + dy*dy + dz*dz);

    if(ufo.id == 0){
        if(ufo.position.y > camera.position.y){
            ufo.fire_timer += dt;

            while(ufo.fire_timer >= 3.0f){
                ufo.fire_timer -= 3.0f;

                if(distance_true < 0.001f)continue;

                float sx = dx / distance_true;
                float sy = dy / distance_true;
                float sz = dz / distance_true;

                float vx = ufo.vx + sx * 100.0f;
                float vy = ufo.vy + sy * 100.0f;
                float vz = ufo.vz + sz * 100.0f;

                float speed = sqrtf(vx*vx + vy*vy + vz*vz);

                if(speed < 0.001f)continue;

                bullets.push_back({
                    {
                        ufo.position.x + sx * 3.0f,
                        ufo.position.y - 3.0f,
                        ufo.position.z + sz * 3.0f
                    },
                    vx / speed,
                    vy / speed,
                    vz / speed,
                    vx, vy, vz,
                    0xFFFF3030
                });
            }
        }else{
            ufo.fire_timer = 0.0f;
        }
    }

    if(ufo.id == 1){
        if(ufo.position.y < camera.position.y && distance_true < 2000.0f){
            ufo.fire_timer += dt;

            while(ufo.fire_timer >= 2.0f){
                ufo.fire_timer -= 2.0f;

                if(distance_true < 0.001f)continue;

                float sx = dx / distance_true;
                float sy = dy / distance_true;
                float sz = dz / distance_true;

                float vx = ufo.vx + sx * 100.0f;
                float vy = ufo.vy + sy * 100.0f;
                float vz = ufo.vz + sz * 100.0f;

                float speed = sqrtf(vx*vx + vy*vy + vz*vz);

                if(speed < 0.001f)continue;

                bullets.push_back({
                    {
                        ufo.position.x + sx * 3.0f,
                        ufo.position.y,
                        ufo.position.z + sz * 3.0f
                    },
                    vx / speed,
                    vy / speed,
                    vz / speed,
                    vx, vy, vz,
                    0xFFFF3030
                });
            }
        }else{
            ufo.fire_timer = 0.0f;
        }
    }
}

void ufo_update(float dt){
    if(ufos.size() == 0){
        if(wave >= 10)return;
        wave++;
        wave_past = true;
        spawn_wave(wave);
    }

    for(auto& ufo : ufos){
        if(ufo.health == 0){
            //Dramatic oof
            if(!ufo.death_started){
                ufo.death_started = true;

                float angle = ((float)rand() / RAND_MAX) * 6.2831853f;
                float drift_speed = 15.0f + ((float)rand() / RAND_MAX) * 30.0f;

                float drift_x = cosf(angle) * drift_speed;
                float drift_z = sinf(angle) * drift_speed;

                ufo.vx += drift_x;
                ufo.vz += drift_z;

                ufo.rotation_t.yaw = atan2f(drift_x, drift_z);

                ufo.rotation_t.roll = (
                    ((float)rand() / RAND_MAX) * 2.0f - 1.0f
                ) * 0.5f;
            }

            //oof
            ufo.death_dive_rate = fminf(
                ufo.death_dive_rate + 0.15f * dt,
                0.35f
            );

            ufo.rotation_t.pitch = fminf(
                1.5707963f,
                ufo.rotation_t.pitch + ufo.death_dive_rate * dt
            );

            //Double gravity bc normal is too slow
            ufo.vy -= 19.6f * dt;

            ufo.position.x += ufo.vx * dt;
            ufo.position.y += ufo.vy * dt;
            ufo.position.z += ufo.vz * dt;

            continue;
        }

        float distance = sqrtf(
            (ufo.position.x - camera.position.x) * (ufo.position.x - camera.position.x) +
            (ufo.position.z - camera.position.z) * (ufo.position.z - camera.position.z)
        );

        float distance_true = sqrtf(
            (ufo.position.x - camera.position.x) * (ufo.position.x - camera.position.x) +
            (ufo.position.y - camera.position.y) * (ufo.position.y - camera.position.y) +
            (ufo.position.z - camera.position.z) * (ufo.position.z - camera.position.z)
        );

        if(distance_true < 2 * ufo.scale + 15){
            camera.health = 0;
            ufo.health = 0;
            std::cout << "ufo v player collided\n";
        }

        if(ufo.id == 0){
            //Flying saucer UFO
            if(distance > 500.0f && distance > 0.001f){
                //Stalking the player/move towards the player
                ufo.vx += (camera.position.x - ufo.position.x) / distance * 8.0f * dt;
                ufo.vz += (camera.position.z - ufo.position.z) / distance * 8.0f * dt;

                float speed = sqrtf(ufo.vx*ufo.vx + ufo.vz*ufo.vz);

                if(speed > 35.0f){
                    ufo.vx *= 35.0f / speed;
                    ufo.vz *= 35.0f / speed;
                }
            }else{
                float damping = expf(-2.0f * dt);
                ufo.vx *= damping;
                ufo.vz *= damping;
            }

            //Stay above player but not too high
            float height_difference = ufo.position.y - camera.position.y;

            if(height_difference < 50.0f){
                //Move up.
                ufo.vy += 8.0f * dt;
            }else if(height_difference > 450.0f){
                //Move down.
                ufo.vy -= 8.0f * dt;
            }else{
                ufo.vy *= expf(-2.0f * dt);
            }

            ufo.vy = fmaxf(-20.0f, fminf(20.0f, ufo.vy));

            //Update position.
            ufo.position.x += ufo.vx * dt;
            ufo.position.y += ufo.vy * dt;
            ufo.position.z += ufo.vz * dt;

            //Ground Proximity Warning System (GPWS) - the thing that says terrain up or smth
            if(ufo.position.y < 80.0f){
                float proximity = (80.0f - ufo.position.y) / 70.0f;
                proximity = fmaxf(0.0f, fminf(1.0f, proximity));

                ufo.vy += 100.0f * proximity * dt;
            }

        }else if(ufo.id == 1){
            // Drone UFO
            if(distance > 500.0f && distance > 0.001f){
                //Stalking the player
                ufo.vx += (camera.position.x - ufo.position.x) / distance * 35.0f * dt;
                ufo.vz += (camera.position.z - ufo.position.z) / distance * 35.0f * dt;

                float speed = sqrtf(ufo.vx*ufo.vx + ufo.vz*ufo.vz);

                if(speed > 110.0f){
                    ufo.vx *= 110.0f / speed;
                    ufo.vz *= 110.0f / speed;
                }
            }else{
                float damping = expf(-2.0f * dt);
                ufo.vx *= damping;
                ufo.vz *= damping;
            }

            //Stay bellow the player
            float height_difference = camera.position.y - ufo.position.y;

            if(height_difference < 50.0f){
                //Move down.
                ufo.vy -= 20.0f * dt;
            }else if(height_difference > 300.0f){
                //Move up.
                ufo.vy += 20.0f * dt;
            }else{
                ufo.vy *= expf(-2.0f * dt);
            }

            ufo.vy = fmaxf(-35.0f, fminf(35.0f, ufo.vy));

            //Update position.
            ufo.position.x += ufo.vx * dt;
            ufo.position.y += ufo.vy * dt;
            ufo.position.z += ufo.vz * dt;

            //Ground Proximity Warning System (GPWS)
            if(ufo.position.y < 10.0f){
                ufo.position.y = 10.0f;
                if(ufo.vy < 0.0f)ufo.vy = 0.0f;
            }
        }

        //Pew pew
        ufo_shoot(ufo, dt);
    }

    for(size_t i = 0; i < ufos.size(); i++){
        if(ufos[i].health == 0)continue;

        for(size_t j = i + 1; j < ufos.size(); j++){
            if(ufos[j].health == 0)continue;

            float radius = 3.0f * ufos[i].scale + 3.0f * ufos[j].scale;

            if(distance_squared(ufos[i].position, ufos[j].position) < radius * radius){
                std::cout << "ufo v ufo collided\n";
                ufos[i].health = 0;
                ufos[j].health = 0;
            }
        }
    }

    for(auto it = bullets.begin(); it != bullets.end();){
        bool hit = false;

        float bullet_speed = sqrtf(
            it->vx * it->vx +
            it->vy * it->vy +
            it->vz * it->vz
        );

        float damage = 4.0f + 3.0f * (bullet_speed / 250.0f);

        if(it->color == 0xFF38A5FF){
            //Player bullet vs UFO
            for(auto& ufo : ufos){
                if(ufo.health <= 0.0f)continue;

                float radius = 5.0f * ufo.scale;

                if(distance_squared(it->position, ufo.position) < radius * radius){
                    ufo.health = fmaxf(0.0f, ufo.health - damage);
                    std::cout << "ufo hit\n";
                    ufo_hit = true;
                    hit = true;
                    break;
                }
            }

        }else if(it->color == 0xFFFF3030){
            //Enemy bullet vs player
            if(distance_squared(it->position, camera.position) < 20 * 20){
                camera.health = fmaxf(0.0f, camera.health - damage);
                std::cout << "player hit\n";
                hit = true;
            }
        }

        if(hit)
            it = bullets.erase(it);
        else
            ++it;
    }

    //Ufo didnt pull up in time - crash into ground
    for(auto it = ufos.begin(); it != ufos.end();){
        if(it->health == 0 && it->position.y <= 0.0f){
            it = ufos.erase(it);
            ufo_dead = true;
        }else{
            ++it;
        }
    }
}