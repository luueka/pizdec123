#ifndef PLAYER_H
#define PLAYER_H

#include <math.h>
#include "block.h"

#define EYE_HEIGHT     1.7f
#define BODY_HEIGHT    1.8f
#define BODY_RADIUS    0.3f
#define GRAVITY       20.0f
#define JUMP_SPEED     7.0f
#define MAP_HALF      20.0f

typedef struct {
    Vector3 feet;
    float velY;
    bool onGround;
} Player;

static bool Touches(Vector3 feet, const Block *b, Vector3 *push)
{
    float hx = b->size.x/2, hy = b->size.y/2, hz = b->size.z/2;
    if (feet.y >= b->center.y + hy - 0.001f) return false;
    if (feet.y + BODY_HEIGHT <= b->center.y - hy + 0.001f) return false;

    Vector3 p = ToLocal(b, feet);
    float dx = p.x - Clamp(p.x, -hx, hx);
    float dz = p.z - Clamp(p.z, -hz, hz);
    float dist = sqrtf(dx*dx + dz*dz);
    if (dist >= BODY_RADIUS) return false;

    Vector3 out = { 0 };
    if (dist > 0.0001f)
    {
        float k = (BODY_RADIUS - dist)/dist;
        out.x = dx*k;
        out.z = dz*k;
    }
    else if (hx - fabsf(p.x) < hz - fabsf(p.z))
        out.x = copysignf(hx - fabsf(p.x) + BODY_RADIUS, p.x);
    else
        out.z = copysignf(hz - fabsf(p.z) + BODY_RADIUS, p.z);

    if (push) *push = Turn(out, b->yaw);
    return true;
}

static bool TouchesAny(Vector3 feet, const Block *blocks, int count)
{
    for (int i = 0; i < count; i++)
        if (Touches(feet, &blocks[i], nullptr)) return true;
    return false;
}

static void UpdatePlayer(Player *p, Vector3 move, const Block *blocks, int count)
{
    float dt = fminf(GetFrameTime(), 0.05f);
    Vector3 push;

    p->feet.x += move.x;
    p->feet.z += move.z;
    for (int i = 0; i < count; i++)
        if (Touches(p->feet, &blocks[i], &push)) p->feet = Vector3Add(p->feet, push);
    p->feet.x = Clamp(p->feet.x, -MAP_HALF + BODY_RADIUS, MAP_HALF - BODY_RADIUS);
    p->feet.z = Clamp(p->feet.z, -MAP_HALF + BODY_RADIUS, MAP_HALF - BODY_RADIUS);

    if (p->onGround && IsKeyPressed(KEY_SPACE)) p->velY = JUMP_SPEED;
    p->velY -= GRAVITY*dt;
    p->feet.y += p->velY*dt;
    p->onGround = false;

    for (int i = 0; i < count; i++)
    {
        const Block *b = &blocks[i];
        if (!Touches(p->feet, b, nullptr)) continue;
        if (p->velY <= 0) { p->feet.y = b->center.y + b->size.y/2; p->onGround = true; }
        else p->feet.y = b->center.y - b->size.y/2 - BODY_HEIGHT;
        p->velY = 0;
    }

    if (p->feet.y <= 0) { p->feet.y = 0; p->velY = 0; p->onGround = true; }
}

#endif