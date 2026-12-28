#ifndef PLAYER_H
#define PLAYER_H

#include <math.h>
#include "block.h"

#define EYE_HEIGHT     1.7f
#define BODY_HEIGHT    1.8f
#define BODY_RADIUS    0.3f
#define GRAVITY       20.0f
#define JUMP_SPEED     8.0f
#define MOVE_SPEED    10.0f    // была скорость камеры raylib (5.4), как в Ultrakill/Doom
#define MAP_HALF      20.0f
#define MAX_SUBSTEP    0.1f    // шаг меньше радиуса тела: сквозь тонкую стену не перескочить
#define SKIN          0.001f   // зазор, чтобы округление float не оставляло ложное касание
#define STEP_HEIGHT   0.6f     // максимальная высота ступеньки, на которую игрок заходит без прыжка
#define STEP_EPSILON  0.002f   // запас по высоте, чтобы ступенька ровно STEP_HEIGHT не считалась стеной

typedef struct {
    Vector3 feet;
    float velY;
    bool onGround;
} Player;

// Пересечение вертикального цилиндра игрока с блоком (блок может быть повёрнут вокруг Y).
// Если push не nullptr, в него записывается горизонтальный вектор выталкивания.
static bool Touches(Vector3 feet, const Block *b, Vector3 *push)
{
    float hx = b->size.x/2, hy = b->size.y/2, hz = b->size.z/2;
    if (feet.y >= b->center.y + hy - 0.001f) return false;
    if (feet.y + BODY_HEIGHT <= b->center.y - hy + 0.001f) return false;

    Vector3 p = ToLocal(b, feet);
    float dx = p.x - Clamp(p.x, -hx, hx);
    float dz = p.z - Clamp(p.z, -hz, hz);
    float dist = sqrtf(dx*dx + dz*dz);
    if (dist >= BODY_RADIUS - SKIN) return false;

    if (push)
    {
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

        *push = Turn(out, b->yaw);
    }
    return true;
}

static bool TouchesAny(Vector3 feet, const Block *blocks, int count)
{
    for (int i = 0; i < count; i++)
        if (Touches(feet, &blocks[i], nullptr)) return true;
    return false;
}

// Пересекается ли проекция игрока на XZ с проекцией блока (без учёта высоты).
static bool OverlapsXZ(Vector3 feet, const Block *b)
{
    Vector3 p = ToLocal(b, feet);
    float hx = b->size.x/2, hz = b->size.z/2;
    float dx = p.x - Clamp(p.x, -hx, hx);
    float dz = p.z - Clamp(p.z, -hz, hz);
    float r = BODY_RADIUS - SKIN;
    return dx*dx + dz*dz < r*r;
}

// Выталкивает игрока из пересечённых блоков.
// false — если за несколько итераций выталкивание не сошлось (игрока зажало).
static bool ResolveOverlaps(Vector3 *feet, const Block *blocks, int count)
{
    for (int iter = 0; iter < 4; iter++)
    {
        bool touched = false;
        for (int i = 0; i < count; i++)
        {
            Vector3 push;
            if (Touches(*feet, &blocks[i], &push))
            {
                feet->x += push.x;
                feet->z += push.z;
                touched = true;
            }
        }
        if (!touched) return true;
    }
    return !TouchesAny(*feet, blocks, count);
}

// Попытка зайти на невысокую ступеньку, если обычное движение упёрлось в блок.
// На поднятой высоте не должно быть стен/потолка, а под новой позицией должна
// быть опора не выше STEP_HEIGHT над текущими ногами. Иначе false.
static bool TryStepUp(Vector3 start, Vector3 target, Vector3 *out, const Block *blocks, int count)
{
    float liftY = start.y + STEP_HEIGHT + STEP_EPSILON;
    Vector3 raised = { target.x, liftY, target.z };
    if (TouchesAny(raised, blocks, count)) return false;

    float support = 0.0f;   // пол на высоте y = 0
    for (int i = 0; i < count; i++)
    {
        const Block *b = &blocks[i];
        float top = b->center.y + b->size.y/2;
        if (top > start.y + 0.001f && top <= liftY && top > support &&
            OverlapsXZ(target, b))
            support = top;
    }
    if (support <= start.y + 0.001f) return false;

    Vector3 candidate = { target.x, support, target.z };
    if (TouchesAny(candidate, blocks, count)) return false;

    *out = candidate;
    return true;
}

// Горизонтальное движение дробим на мелкие шаги. Если шаг свободен — идём.
// Если упёрлись в блок — пробуем подняться на ступеньку (не выше STEP_HEIGHT),
// иначе выталкиваемся/скользим вдоль стены; неразрешимый шаг откатываем.
// Так игрок не может проскочить сквозь стену или оказаться внутри неё,
// но спокойно заходит на небольшие ступени и бордюры.
static void MoveHorizontal(Player *p, float dx, float dz, const Block *blocks, int count)
{
    float length = sqrtf(dx*dx + dz*dz);
    if (length <= 0.00001f) return;

    int steps = (int)ceilf(length/MAX_SUBSTEP);
    if (steps < 1) steps = 1;
    dx /= steps;
    dz /= steps;

    for (int s = 0; s < steps; s++)
    {
        Vector3 start = p->feet;
        Vector3 target = start;
        target.x = Clamp(start.x + dx, -MAP_HALF + BODY_RADIUS, MAP_HALF - BODY_RADIUS);
        target.z = Clamp(start.z + dz, -MAP_HALF + BODY_RADIUS, MAP_HALF - BODY_RADIUS);

        if (!TouchesAny(target, blocks, count))
        {
            p->feet = target;
            continue;
        }

        // на ступеньку заходим только с земли: в воздухе (прыжок/падение)
        // игрок не должен притягиваться к ступеням
        if (p->onGround && TryStepUp(start, target, &p->feet, blocks, count))
            continue;

        Vector3 resolved = target;
        if (ResolveOverlaps(&resolved, blocks, count))
            p->feet = resolved;
        // не разрешилось — остаёмся в start (он гарантированно свободен)
    }
}

// Вертикальное движение: приземление только на поверхность, которая была
// под ногами и которую игрок реально пересёк сверху вниз за этот кадр.
// Горизонтальное пересечение со стеной никогда не считается приземлением.
static void MoveVertical(Player *p, float dt, const Block *blocks, int count)
{
    if (p->onGround && IsKeyPressed(KEY_SPACE)) p->velY = JUMP_SPEED;
    p->velY -= GRAVITY*dt;

    float prevY = p->feet.y;
    float nextY = prevY + p->velY*dt;
    p->onGround = false;

    if (p->velY <= 0)
    {
        float landing = 0.0f;   // пол на высоте y = 0
        for (int i = 0; i < count; i++)
        {
            const Block *b = &blocks[i];
            float top = b->center.y + b->size.y/2;
            if (top <= prevY + 0.001f && top >= nextY - 0.001f && OverlapsXZ(p->feet, b))
                if (top > landing) landing = top;
        }
        if (nextY <= landing)
        {
            nextY = landing;
            p->velY = 0;
            p->onGround = true;
        }
    }
    else
    {
        float prevHead = prevY + BODY_HEIGHT;
        float nextHead = nextY + BODY_HEIGHT;
        float ceiling = INFINITY;
        for (int i = 0; i < count; i++)
        {
            const Block *b = &blocks[i];
            float bottom = b->center.y - b->size.y/2;
            if (bottom >= prevHead - 0.001f && bottom <= nextHead + 0.001f && OverlapsXZ(p->feet, b))
                if (bottom < ceiling) ceiling = bottom;
        }
        if (nextHead >= ceiling)
        {
            nextY = ceiling - BODY_HEIGHT;
            p->velY = 0;
        }
    }

    p->feet.y = nextY;
}

// wishDir: единичное направление желаемого движения по горизонтали (или {0})
static void UpdatePlayer(Player *p, Vector3 wishDir, const Block *blocks, int count)
{
    float dt = fminf(GetFrameTime(), 0.05f);

    MoveHorizontal(p, wishDir.x*MOVE_SPEED*dt, wishDir.z*MOVE_SPEED*dt, blocks, count);
    MoveVertical(p, dt, blocks, count);
}

#endif
