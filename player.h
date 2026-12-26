// player.h: прыжок, гравитация и коллизии
#ifndef PLAYER_H
#define PLAYER_H

#include "raylib.h"
#include "raymath.h"

#define EYE_HEIGHT     1.7f
#define BODY_HEIGHT    1.8f
#define BODY_RADIUS    0.3f
#define GRAVITY       20.0f
#define JUMP_SPEED     7.0f
#define MAP_HALF      20.0f    // половина размера пола

typedef struct {
    Vector3 feet;
    float velY;
    bool onGround;
} Player;

// строгое пересечение: касание не считается столкновением
static bool HitsBox(Vector3 f, BoundingBox b)
{
    return f.x + BODY_RADIUS > b.min.x && f.x - BODY_RADIUS < b.max.x &&
           f.y + BODY_HEIGHT > b.min.y && f.y               < b.max.y &&
           f.z + BODY_RADIUS > b.min.z && f.z - BODY_RADIUS < b.max.z;
}

static bool HitsAny(Vector3 f, const BoundingBox *boxes, int count)
{
    for (int i = 0; i < count; i++)
        if (HitsBox(f, boxes[i])) return true;
    return false;
}

// move: желаемое смещение по горизонтали за этот кадр
static void UpdatePlayer(Player *p, Vector3 move, const BoundingBox *boxes, int count)
{
    float dt = GetFrameTime();
    if (dt > 0.05f) dt = 0.05f;    // чтобы не проваливаться при лагах

    // оси проверяются по отдельности, поэтому вдоль стены можно скользить
    Vector3 next = p->feet;
    next.x = Clamp(next.x + move.x, -MAP_HALF + BODY_RADIUS, MAP_HALF - BODY_RADIUS);
    if (!HitsAny(next, boxes, count)) p->feet.x = next.x;

    next = p->feet;
    next.z = Clamp(next.z + move.z, -MAP_HALF + BODY_RADIUS, MAP_HALF - BODY_RADIUS);
    if (!HitsAny(next, boxes, count)) p->feet.z = next.z;

    if (p->onGround && IsKeyPressed(KEY_SPACE)) p->velY = JUMP_SPEED;

    p->velY -= GRAVITY*dt;
    p->feet.y += p->velY*dt;
    p->onGround = false;

    for (int i = 0; i < count; i++)
    {
        if (!HitsBox(p->feet, boxes[i])) continue;

        if (p->velY <= 0) { p->feet.y = boxes[i].max.y; p->onGround = true; }
        else p->feet.y = boxes[i].min.y - BODY_HEIGHT;
        p->velY = 0;
    }

    if (p->feet.y <= 0) { p->feet.y = 0; p->velY = 0; p->onGround = true; }
}

#endif