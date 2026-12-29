#ifndef RAGDOLL_H
#define RAGDOLL_H

#include <math.h>
#include <stdint.h>
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "inventory.h"
#include "stats.h"

#define STAND_AT 0.5f       // при какой доле хп полутруп встаёт сам

struct Down {
    bool down, manual;              // manual: лёг по !ragdoll, сам не встаёт
    bool wasCarried;
    uint8_t carriedBy, carrying;    // id игроков, 0 = никто
    Vector3 vel, safe;
    float noCarry;
};
static Down me = {};

static void Knock(Vector3 v) { me.vel = Vector3Add(me.vel, v); }

static void GoDown(Player *p, bool manual)
{
    me = Down{};
    me.down = true;
    me.manual = manual;
    p->velY = 3.0f;
    p->onGround = false;
}

static void StandUp(Player *p, const Block *blocks, int count)
{
    me = Down{};
    while (TouchesAny(p->feet, blocks, count)) p->feet.y += 0.5f;
}

static void UpdateDowned(Player *p, Stats *s, const Block *blocks, int count,
                         bool carried, Vector3 carrier, float yaw)
{
    float dt = fminf(GetFrameTime(), 0.05f);
    me.noCarry -= dt;
    if (carried)        // на руках не хилимся
    {
        Vector3 f = { sinf(yaw*DEG2RAD), 0, cosf(yaw*DEG2RAD) };
        p->feet = Vector3Add(carrier, Vector3{ f.x*0.8f, 0.7f, f.z*0.8f });
        p->velY = 0;
        me.vel = Vector3{};
        me.safe = carrier;
        me.wasCarried = true;
        return;
    }
    if (me.wasCarried && TouchesAny(p->feet, blocks, count)) p->feet = me.safe;
    me.wasCarried = false;

    UpdateStats(s, dt);
    MoveHorizontal(p, me.vel.x*dt, me.vel.z*dt, blocks, count);
    if (me.vel.y > 0) { p->velY = fmaxf(p->velY, me.vel.y); me.vel.y = 0; }
    bool grounded = p->onGround;
    p->onGround = false;            // лёжа не прыгаем
    MoveVertical(p, dt, blocks, count);
    me.vel = Vector3Scale(me.vel, expf((grounded ? -6.0f : -0.5f)*dt));

    if (!me.manual && s->hp >= s->maxHp*STAND_AT) StandUp(p, blocks, count);
}

// ---------- тряпичное тело: 6 точек (голова, пояс, ноги) ----------

struct Rag { bool live; float hp; Vector3 p[6], old[6]; };

static void RagKick(Rag *r, Vector3 v)
{
    for (int i = 0; i < 6; i++)
    {
        float k = GetRandomValue(30, 150)*0.0001f;
        r->old[i] = Vector3Subtract(r->old[i], Vector3Scale(v, k));
    }
}

static void RagLink(Rag *r, int a, int b, float len)
{
    Vector3 d = Vector3Subtract(r->p[b], r->p[a]);
    float l = Vector3Length(d);
    if (l < 0.0001f) return;
    d = Vector3Scale(d, 0.5f*(l - len)/l);
    r->p[a] = Vector3Add(r->p[a], d);
    r->p[b] = Vector3Subtract(r->p[b], d);
}

static void UpdateRag(Rag *r, Vector3 anchor, float hp, bool carried,
                      const Block *blocks, int count)
{
    float dt = fminf(GetFrameTime(), 0.033f);
    if (!r->live)
    {
        for (int i = 0; i < 6; i++)
        {
            r->p[i] = Vector3Add(anchor, Vector3{ (i%2) ? 0.45f : -0.45f, 1.8f - 0.9f*(i/2), 0 });
            r->old[i] = r->p[i];
            r->old[i].z += 0.03f*(1 - i/2);     // толчок, чтобы завалился
        }
        r->live = true;
        r->hp = hp;
    }
    if (hp < r->hp - 0.5f) RagKick(r, Vector3{ (float)GetRandomValue(-3, 3), 5.0f, (float)GetRandomValue(-3, 3) });
    r->hp = hp;

    for (int i = 0; i < 6; i++)
    {
        Vector3 v = Vector3Scale(Vector3Subtract(r->p[i], r->old[i]), 0.97f);
        r->old[i] = r->p[i];
        r->p[i] = Vector3Add(r->p[i], v);
        r->p[i].y -= GRAVITY*dt*dt;
    }
    for (int it = 0; it < 5; it++)
    {
        Vector3 mid = Vector3Scale(Vector3Add(r->p[2], r->p[3]), 0.5f);
        Vector3 pull = Vector3Subtract(Vector3Add(anchor, Vector3{ 0, carried ? 0.4f : 0.15f, 0 }), mid);
        if (!carried) pull = Vector3Scale(pull, 0.3f);
        r->p[2] = Vector3Add(r->p[2], pull);
        r->p[3] = Vector3Add(r->p[3], pull);

        for (int i = 0; i < 6; i += 2) RagLink(r, i, i + 1, 0.9f);
        for (int i = 0; i < 4; i++) RagLink(r, i, i + 2, 0.9f);
        RagLink(r, 0, 3, 1.27f); RagLink(r, 1, 2, 1.27f);
        RagLink(r, 2, 5, 1.27f); RagLink(r, 3, 4, 1.27f);

        for (int i = 0; i < 6; i++)
        {
            bool floor = r->p[i].y < 0.04f;
            if (floor) r->p[i].y = 0.04f;
            if (HitBlock(r->p[i], 0.02f, blocks, count)) r->p[i] = r->old[i];
            else if (floor) r->old[i] = Vector3Lerp(r->old[i], r->p[i], 0.3f);
        }
    }
}

// рисовать внутри BeginMode3D под шейдером cutout
static void DrawRag(const Rag *r, Texture2D tex)
{
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlSetTexture(tex.id ? tex.id : rlGetTextureIdDefault());
    rlBegin(RL_QUADS);
    rlColor4ub(235, 230, 255, 255);
    for (int s = 0; s < 2; s++)
    {
        int i = s*2;
        const int order[4] = { i, i + 2, i + 3, i + 1 };
        const float u[4] = { 0, 0, 1, 1 };
        const float v[4] = { s*0.5f, s*0.5f + 0.5f, s*0.5f + 0.5f, s*0.5f };
        for (int k = 0; k < 4; k++)
        {
            rlTexCoord2f(u[k], v[k]);
            rlVertex3f(r->p[order[k]].x, r->p[order[k]].y, r->p[order[k]].z);
        }
    }
    rlEnd();
    rlSetTexture(0);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
}

#endif