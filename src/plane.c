#include <math.h>

#include "projection.h"

#define PLANE_ACCELERATION 20
#define GRAVITY 9.8

void move_plane(){
    float ax = sinf(camera.rotation.yaw) * PLANE_ACCELERATION;
    float ay = sinf(camera.rotation.pitch) * PLANE_ACCELERATION;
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
}