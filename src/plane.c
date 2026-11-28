#include <math.h>
#include <stdbool.h>

#define MARKER

#include "export.h"
#include "projection.h"

#define PLANE_ACCELERATION 1
#define GRAVITY 1

typedef struct{
    bool w;
    bool a;
    bool s;
    bool d;
} keys_t;

keys_t keys;


EXPORT void controls(bool w, bool a, bool s, bool d){
    keys.w = w;
    keys.a = a;
    keys.s = s;
    keys.d = d;
}

void move_plane(){
    float ax = sinf(camera.rotation.yaw) * PLANE_ACCELERATION;
    float ay = -sinf(camera.rotation.pitch) * PLANE_ACCELERATION;
    float az = cosf(camera.rotation.yaw) * PLANE_ACCELERATION;

    ay -= sinf(camera.rotation.pitch) * GRAVITY;

    camera.vx += ax;
    camera.vy += ay;
    camera.vz += az;

    camera.vx *= 0.9;
    camera.vy *= 0.9;
    camera.vz *= 0.9;

    camera.position.x += camera.vx;
    camera.position.y += camera.vy;
    camera.position.z += camera.vz;

    camera.rotation.roll += (float)keys.a * 0.349066f * 0.5;
    camera.rotation.roll -= (float)keys.d * 0.349066f * 0.5;
    camera.rotation.pitch -= (float)keys.w * cosf(camera.rotation.roll) * 0.523599f * 0.1;
    camera.rotation.yaw -= (float)keys.w * sinf(camera.rotation.roll) * 0.523599f * 0.1;
    camera.rotation.pitch += (float)keys.s * cosf(camera.rotation.roll) * 0.174533f * 0.1;
    camera.rotation.yaw += (float)keys.s * sinf(camera.rotation.roll) * 0.174533f * 0.1;
}