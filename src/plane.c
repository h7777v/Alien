#include <math.h>
#include <stdbool.h>

#define MARKER

#include "export.h"
#include "projection.h"

#define PLANE_ACCELERATION 20
#define GRAVITY 9.8

typedef struct{
    bool w;
    bool a;
    bool s;
    bool d;
    bool fire;
} keys_t;

keys_t keys;

EXPORT void controls(bool w, bool a, bool s, bool d, bool shoot){
    keys.w = w;
    keys.a = a;
    keys.s = s;
    keys.d = d;
    keys.fire = shoot;
}

void move_plane(float dt){
    static float death_dive_rate = 0.0f;

    if(camera.health > 0.0f){
        camera.rotation.roll += (float)keys.a * 0.523599f * dt;
        camera.rotation.roll -= (float)keys.d * 0.523599f * dt;

        camera.rotation.pitch -= (float)keys.w * cosf(camera.rotation.roll) * 0.523599f * dt;
        camera.rotation.yaw -= (float)keys.w * sinf(camera.rotation.roll) * 0.523599f * dt;

        camera.rotation.pitch += (float)keys.s * cosf(camera.rotation.roll) * 0.174533f * dt;
        camera.rotation.yaw += (float)keys.s * sinf(camera.rotation.roll) * 0.174533f * dt;

    }else{
        death_dive_rate = fminf(
            death_dive_rate + 0.15f * dt,
            0.35f
        );

        camera.rotation.pitch = fminf(
            1.5707963f,
            camera.rotation.pitch + death_dive_rate * dt
        );
    }

    float fx = sinf(camera.rotation.yaw) * cosf(camera.rotation.pitch);
    float fy = -sinf(camera.rotation.pitch);
    float fz = cosf(camera.rotation.yaw) * cosf(camera.rotation.pitch);

    float ax = fx * PLANE_ACCELERATION;
    float ay = fy * PLANE_ACCELERATION;
    float az = fz * PLANE_ACCELERATION;

    ay += GRAVITY * cosf(camera.rotation.pitch) * cosf(camera.rotation.roll);
    ay -= GRAVITY;

    camera.vx += ax * dt;
    camera.vy += ay * dt;
    camera.vz += az * dt;

    float damping = powf(0.9f, dt);

    camera.vx *= damping;
    camera.vy *= damping;
    camera.vz *= damping;

    float forward_speed =
        camera.vx * fx +
        camera.vy * fy +
        camera.vz * fz;

    float side_x = camera.vx - fx * forward_speed;
    float side_y = camera.vy - fy * forward_speed;
    float side_z = camera.vz - fz * forward_speed;

    float side_damping = expf(-4.0f * dt);

    camera.vx -= side_x * (1.0f - side_damping);
    camera.vy -= side_y * (1.0f - side_damping);
    camera.vz -= side_z * (1.0f - side_damping);

    float speed = sqrtf(
        camera.vx * camera.vx +
        camera.vy * camera.vy +
        camera.vz * camera.vz
    );

    if(speed > 0.001f){
        float vx = camera.vx / speed;
        float vy = camera.vy / speed;
        float vz = camera.vz / speed;

        float grip = 1.0f - expf(-4.0f * dt);

        vx += (fx - vx) * grip;
        vy += (fy - vy) * grip;
        vz += (fz - vz) * grip;

        float length = sqrtf(vx * vx + vy * vy + vz * vz);
        if(length > 0.0001f){
            vx /= length;
            vy /= length;
            vz /= length;
        }

        camera.vx = vx * speed;
        camera.vy = vy * speed;
        camera.vz = vz * speed;
    }

    camera.position.x += camera.vx * dt;
    camera.position.y += camera.vy * dt;
    camera.position.z += camera.vz * dt;
}
