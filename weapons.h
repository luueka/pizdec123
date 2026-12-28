#ifndef WEAPONS_H
#define WEAPONS_H

#include <math.h>
#include <stdint.h>
#include "raylib.h"
#include "raymath.h"
#include "block.h"
#include "player.h"
#include "hands.h"

#define SG_AMMO        2
#define SG_COOLDOWN    0.35f
#define SG_RELOAD      1.6f
#define SG_PELLETS    10
#define SG_SPREAD      0.07f
#define SG_JUMP       14.0f    // сила подброса
#define SG_SMOKE       2.2f    // сколько дымит после последнего патрона
#define SG_JUMP_DIST   4.5f    // подбрасывает, только если стреляешь в поверхность ближе этого
#define MAX_HITS      40

// картинка в руке (в координатах 640x360). ПОДКРУТИ ПОД СЕБЯ
#define GUN_HEIGHT   240.0f
#define GUN_RIGHT    590.0f    // правый нижний угол картинки (вокруг него она вращается)
#define GUN_SINK      40.0f    // насколько низ спрятан за краем экрана, чтобы не было видно обрез
#define MUZZLE_X       0.07f   // где дуло на картинке (доли)
#define MUZZLE_Y       0.07f

// Цель для дроби (другой игрок в мультиплеере): вертикальный цилиндр.
struct ShotTarget {
    Vector3 feet;
    float radius;
    float height;
    int tag;                // id игрока, в которого попали
};

// Результат выстрела: куда прилетела каждая дробинка (для сети и эффектов).
struct ShotResult {
    bool fired;
    Vector3 origin;
    Vector3 look;
    Vector3 end[SG_PELLETS];    // точка попадания (или конец полёта)
    uint8_t hit[SG_PELLETS];    // 1 — во что-то попали (мир или игрок)
    int hitTag[SG_PELLETS];     // id игрока, если попали в него, иначе -1
};

#define SHOT_RANGE 48.0f

struct Gun {
    int ammo = SG_AMMO;
    float cooldown = 0, reload = 0, kick = 0, flash = 0;
    float equip = 0;            // 0..1: доставание ствола
    float lag = 0;              // инерция при прыжке и падении
    float smoke = 0;            // сколько ещё дымить
    Vector2 muzzle = {};        // где сейчас дуло на экране
    Vector3 push = {};          // горизонтальная отдача игрока
    Vector3 hits[MAX_HITS];
    float hitTime[MAX_HITS] = {};
    int nextHit = 0;
};

// расстояние до ближайшей поверхности (пол или блок)
static float RayWorld(Ray ray, const Block *blocks, int count)
{
    float best = 100.0f;
    if (ray.direction.y < -0.001f) best = fminf(best, -ray.position.y/ray.direction.y);
    for (int i = 0; i < count; i++)
    {
        const Block *b = &blocks[i];
        Ray local = { ToLocal(b, ray.position), Turn(ray.direction, -b->yaw) };
        Vector3 h = Vector3Scale(b->size, 0.5f);
        RayCollision c = GetRayCollisionBox(local, BoundingBox{ Vector3Negate(h), h });
        if (c.hit && c.distance > 0 && c.distance < best) best = c.distance;
    }
    return best;
}

static void StartReload(Gun *g)
{
    if (g->reload <= 0 && g->ammo < SG_AMMO) g->reload = SG_RELOAD;
}

// Пересечение луча с вертикальным цилиндром (игрок). -1 — не попали.
static float RayCylinder(Vector3 o, Vector3 d, Vector3 feet, float radius, float height)
{
    float ox = o.x - feet.x, oz = o.z - feet.z;
    float a = d.x*d.x + d.z*d.z;
    if (a < 1e-8f)
    {
        if (ox*ox + oz*oz > radius*radius) return -1.0f;
        if (d.y > 0 && o.y <= feet.y) return (feet.y - o.y)/d.y;
        return -1.0f;
    }
    float b = 2.0f*(ox*d.x + oz*d.z);
    float c = ox*ox + oz*oz - radius*radius;
    float disc = b*b - 4.0f*a*c;
    if (disc < 0) return -1.0f;
    float sq = sqrtf(disc);
    float t0 = (-b - sq)/(2.0f*a);
    float t1 = (-b + sq)/(2.0f*a);
    float ts[2] = { t0, t1 };
    for (int k = 0; k < 2; k++)
    {
        float t = ts[k];
        if (t <= 0.05f) continue;
        float y = o.y + d.y*t;
        if (y >= feet.y && y <= feet.y + height) return t;
    }
    return -1.0f;
}

static void FireShotgun(Gun *g, Player *p, Vector3 eye, Vector3 look,
                        const Block *blocks, int count,
                        const ShotTarget *targets = nullptr, int targetCount = 0,
                        ShotResult *result = nullptr)
{
    if (result) *result = ShotResult{};
    if (g->cooldown > 0 || g->reload > 0) return;
    if (g->ammo <= 0) { StartReload(g); return; }
    g->ammo--;
    g->cooldown = SG_COOLDOWN;
    g->kick = 1.0f;
    g->flash = 0.07f;
    if (result) { result->fired = true; result->origin = eye; result->look = look; }

    for (int i = 0; i < SG_PELLETS; i++)
    {
        Vector3 dir = look;
        dir.x += GetRandomValue(-100, 100)*0.01f*SG_SPREAD;
        dir.y += GetRandomValue(-100, 100)*0.01f*SG_SPREAD;
        dir.z += GetRandomValue(-100, 100)*0.01f*SG_SPREAD;
        dir = Vector3Normalize(dir);
        Ray ray = { eye, dir };
        float worldD = RayWorld(ray, blocks, count);
        float best = worldD >= 100.0f ? 100.0f : worldD;
        bool hitSomething = worldD < 100.0f;
        int tag = -1;

        // дробь задевает других игроков (friendly fire)
        for (int j = 0; j < targetCount; j++)
        {
            float t = RayCylinder(eye, dir, targets[j].feet, targets[j].radius, targets[j].height);
            if (t > 0.05f && t <= SHOT_RANGE && t < best)
            {
                best = t;
                tag = targets[j].tag;
                hitSomething = true;
            }
        }

        if (hitSomething)
        {
            // маркер попадания (оранжевый кубик)
            Vector3 h = Vector3Add(eye, Vector3Scale(dir, tag >= 0 ? best : best - 0.03f));
            g->hits[g->nextHit] = h;
            g->hitTime[g->nextHit] = 3.0f;
            g->nextHit = (g->nextHit + 1)%MAX_HITS;
        }
        if (result)
        {
            result->end[i] = Vector3Add(eye, Vector3Scale(dir, hitSomething ? best : SHOT_RANGE));
            result->hit[i] = hitSomething ? 1 : 0;
            result->hitTag[i] = tag;
        }
    }

    // отдача: летим в сторону, противоположную выстрелу
    if (RayWorld(Ray{ eye, look }, blocks, count) < SG_JUMP_DIST)
    {
        g->push = Vector3{ -look.x*SG_JUMP, 0, -look.z*SG_JUMP };
        if (look.y < -0.2f)
        {
            p->velY = fmaxf(p->velY, 0.0f)*0.5f - look.y*SG_JUMP;
            p->onGround = false;
        }
    }
    if (g->ammo == 0) { g->smoke = SG_SMOKE; StartReload(g); }
}

static void UpdateGun(Gun *g, Player *p, bool holding, const Block *blocks, int count)
{
    float dt = fminf(GetFrameTime(), 0.05f);
    g->cooldown -= dt;
    g->flash -= dt;
    g->smoke = holding ? g->smoke - dt : 0.0f;
    g->kick *= expf(-7.0f*dt);
    g->equip = holding ? fminf(1.0f, g->equip + dt*4.0f) : 0.0f;
    float target = Clamp(p->velY*1.5f, -12.0f, 20.0f);
    g->lag = Lerp(g->lag, target, 1.0f - expf(-10.0f*dt));
    for (int i = 0; i < MAX_HITS; i++) g->hitTime[i] -= dt;

    if (!holding) g->reload = 0;        // убрал ствол: перезарядка сбита
    else if (IsKeyPressed(KEY_R)) StartReload(g);
    if (g->reload > 0)
    {
        g->reload -= dt;
        if (g->reload <= 0) g->ammo = SG_AMMO;
    }

    MoveHorizontal(p, g->push.x*dt, g->push.z*dt, blocks, count);
    g->push = Vector3Scale(g->push, expf((p->onGround ? -10.0f : -1.5f)*dt));
}

static void DrawHits(const Gun *g)
{
    for (int i = 0; i < MAX_HITS; i++)
        if (g->hitTime[i] > 0) DrawCube(g->hits[i], 0.06f, 0.06f, 0.06f, ORANGE);
}

static void DrawGunView(Gun *g, const Hands *h, Texture2D tex, Color tint)
{
    float t = h->time;
    // дыхание и мелкая дрожь
    float x = sinf(t*0.9f)*2.0f + sinf(t*13.0f)*sinf(t*7.3f)*0.6f;
    float y = sinf(t*1.8f)*3.0f + sinf(t*11.0f)*sinf(t*5.1f)*0.6f;
    float angle = sinf(t*1.3f)*0.8f;
    // шаги: восьмёрка с лёгким наклоном
    x += sinf(h->phase)*12.0f*h->walk;
    y += fabsf(cosf(h->phase))*10.0f*h->walk;
    angle += sinf(h->phase)*1.5f*h->walk;
    // инерция мыши и прыжка
    x += h->sway.x;
    y += h->sway.y + g->lag;
    angle += h->sway.x*0.25f;
    // отдача: назад и дуло вверх
    x += g->kick*24.0f;
    y += g->kick*20.0f;
    angle += g->kick*14.0f;
    // доставание
    float hide = (1.0f - g->equip)*(1.0f - g->equip);
    y += hide*150.0f;
    angle += hide*25.0f;
    // перезарядка: опустить, наклонить, два щелчка патронов
    if (g->reload > 0)
    {
        float q = 1.0f - g->reload/SG_RELOAD;           // 0..1
        float down = Clamp(fminf(q, 1.0f - q)*4.0f, 0.0f, 1.0f);
        down = down*down*(3.0f - 2.0f*down);
        float click = powf(fmaxf(0.0f, sinf(q*PI*6.0f)), 4.0f)*((q > 0.33f && q < 0.67f) ? 1.0f : 0.0f);
        y += down*65.0f + click*9.0f;
        angle += down*28.0f - click*4.0f;
    }

    float w = tex.width*GUN_HEIGHT/tex.height;
    Rectangle src = { 0, 0, (float)tex.width, (float)tex.height };
    Rectangle dst = { GUN_RIGHT + x, 360.0f + GUN_SINK + y, w, GUN_HEIGHT };
    Vector2 origin = { w, GUN_HEIGHT };

    Vector2 local = { MUZZLE_X*w - origin.x, MUZZLE_Y*GUN_HEIGHT - origin.y };
    Vector2 m = Vector2Rotate(local, angle*DEG2RAD);
    g->muzzle = Vector2{ m.x + dst.x, m.y + dst.y };
    m = g->muzzle;
    if (g->flash > 0)
    {
        DrawCircleGradient({m.x, m.y}, 55.0f, YELLOW, BLANK);
        DrawCircleV(m, 11.0f, WHITE);
    }
    DrawTexturePro(tex, src, dst, origin, angle, tint);
}

#endif