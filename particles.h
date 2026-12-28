#ifndef PARTICLES_H
#define PARTICLES_H

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "lights.h"

#define MAX_PTEX      16
#define MAX_EMITTERS  64
#define MAX_PUFFS     40

// новая анимация: имя сюда, кол-во в ANIM_COUNTS, case в DrawEmitter
enum { ANIM_SMOKE, ANIM_FIRE, ANIM_FOUNTAIN, ANIM_FALL, ANIM_ORBIT, ANIM_BURST, ANIM_TOTAL };
static const char *ANIM_NAMES[ANIM_TOTAL] = { "Дым", "Огонь", "Фонтан", "Падение", "Кружение", "Взрыв" };
static const int ANIM_COUNTS[ANIM_TOTAL] = { 14, 20, 30, 30, 10, 24 };

struct Emitter { Vector3 pos; int anim; float size; char tex[64]; };
struct Puff    { Vector2 pos; float age, rot, drift; };   // age <= 0: пусто

struct Particles {
    Texture2D tex[MAX_PTEX];
    char names[MAX_PTEX][64];
    int texCount;
    Emitter list[MAX_EMITTERS];
    int count, selected;
    bool dragging;
    Puff puffs[MAX_PUFFS];      // дым из ствола (2D)
    float puffTimer;
};

static int FindTex(const Particles *p, const char *name)
{
    for (int i = 0; i < p->texCount; i++)
        if (strcmp(p->names[i], name) == 0) return i;
    return -1;
}

static void LoadParticles(Particles *p)
{
    p->selected = -1;
    if (DirectoryExists("particles"))
    {
        FilePathList files = LoadDirectoryFiles("particles");
        for (unsigned int i = 0; i < files.count && p->texCount < MAX_PTEX; i++)
        {
            Texture2D t = {};
            if (IsFileExtension(files.paths[i], ".gif"))
                t = LoadGif(files.paths[i]);    // кадры крутит UpdateGifs()
            else if (IsFileExtension(files.paths[i], ".png"))
            {
                Image img = LoadImage(files.paths[i]);
                if (!img.data) continue;
                int big = img.width > img.height ? img.width : img.height;
                if (big > 256) ImageResize(&img, img.width*256/big, img.height*256/big);
                t = LoadTextureFromImage(img);
                UnloadImage(img);
            }
            if (t.id == 0) continue;
            SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
            p->tex[p->texCount] = t;
            snprintf(p->names[p->texCount++], 64, "%s", GetFileName(files.paths[i]));
        }
        UnloadDirectoryFiles(files);
    }

    FILE *f = fopen("particles.txt", "r");
    if (!f) return;
    Emitter e;
    while (p->count < MAX_EMITTERS &&
           fscanf(f, "%f %f %f %d %f %63[^\r\n]", &e.pos.x, &e.pos.y, &e.pos.z,
                  &e.anim, &e.size, e.tex) == 6)
    {
        if (e.anim < 0 || e.anim >= ANIM_TOTAL) e.anim = 0;
        p->list[p->count++] = e;
    }
    fclose(f);
}

static void SaveParticles(const Particles *p)
{
    FILE *f = fopen("particles.txt", "w");
    if (!f) return;
    for (int i = 0; i < p->count; i++)
    {
        const Emitter *e = &p->list[i];
        fprintf(f, "%f %f %f %d %f %s\n", e->pos.x, e->pos.y, e->pos.z,
                e->anim, e->size, e->tex);
    }
    fclose(f);
}

// билд мод. Вызывать после UpdateLamps и до UpdateEditor
static void UpdateEmitters(Particles *p, Editor *ed, Lights *l)
{
    Vector2 mouse = GetMousePosition();
    Ray ray = GetScreenToWorldRay(mouse, ed->cam);

    if (IsKeyPressed(KEY_P) && p->count < MAX_EMITTERS && p->texCount > 0)
    {
        Emitter e = { SurfacePoint(ed, ray), ANIM_SMOKE, 1.0f, "" };
        int smoke = FindTex(p, "smoke.png");
        snprintf(e.tex, 64, "%s", p->names[smoke < 0 ? 0 : smoke]);
        p->list[p->count] = e;
        p->selected = p->count++;
        l->selected = -1;
        ClearSelection(ed);
    }
    if (IsKeyPressed(KEY_N) || IsKeyPressed(KEY_L)) p->selected = -1;

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT) &&
        !OverUI(ed, mouse))
    {
        p->selected = -1;
        float best = 1e9f;
        for (int i = 0; i < p->count; i++)
        {
            RayCollision c = GetRayCollisionSphere(ray, p->list[i].pos, 0.3f);
            if (c.hit && c.distance < best) { best = c.distance; p->selected = i; }
        }
        if (p->selected >= 0)
        {
            p->dragging = true;
            l->selected = -1;
            ClearSelection(ed);
            ed->skipClick = true;
        }
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) p->dragging = false;
    if (p->selected < 0) return;

    Emitter *e = &p->list[p->selected];
    Vector2 d = GetMouseDelta();
    if (p->dragging && (d.x != 0 || d.y != 0)) e->pos = SurfacePoint(ed, ray);
    if (IsKeyPressed(KEY_V)) e->anim = (e->anim + 1)%ANIM_TOTAL;
    if (IsKeyPressed(KEY_F) && p->texCount > 0)
        snprintf(e->tex, 64, "%s", p->names[(FindTex(p, e->tex) + 1)%p->texCount]);
    if (IsKeyPressed(KEY_MINUS)) e->size = fmaxf(e->size - 0.25f, 0.25f);
    if (IsKeyPressed(KEY_EQUAL)) e->size = fminf(e->size + 0.25f, 8.0f);
    if (IsKeyPressed(KEY_DELETE) || IsKeyPressed(KEY_BACKSPACE))
    {
        *e = p->list[--p->count];
        p->selected = -1;
        p->dragging = false;
    }
}

// псевдослучайное 0..1, одинаковое каждый кадр
static float Hash(int n)
{
    float v = sinf(n*12.9898f)*43758.5453f;
    return v - floorf(v);
}

static void DrawEmitter(const Emitter *e, Texture2D tex, Camera3D cam, int seed)
{
    int n = ANIM_COUNTS[e->anim];
    float s = e->size, t = (float)GetTime();
    for (int i = 0; i < n; i++)
    {
        int id = seed*100 + i;
        float a = Hash(id)*2*PI, r = Hash(id + 37), q = Hash(id + 71);
        float life = 2.0f;
        if (e->anim == ANIM_SMOKE || e->anim == ANIM_FALL) life = 4.0f;
        if (e->anim == ANIM_FIRE) life = 0.9f;
        float k = t/life + (e->anim == ANIM_BURST ? 0.0f : (float)i/n);
        k -= floorf(k);                 // 0..1: возраст частицы
        float dx = cosf(a), dz = sinf(a);
        Vector3 o = {};
        float size = s, alpha = sinf(k*PI);
        Color c = WHITE;
        switch (e->anim)
        {
        case ANIM_SMOKE:
            o = Vector3{ dx*r*k*s, k*2.5f*s, dz*r*k*s };
            size = s*(0.5f + 1.5f*k);
            alpha *= 0.7f;
            break;
        case ANIM_FIRE:
            o = Vector3{ dx*r*0.3f*s*(1 - k), k*1.3f*s, dz*r*0.3f*s*(1 - k) };
            size = s*(0.7f - 0.5f*k);
            c = Color{ 255, (unsigned char)(210 - 170*k), 40, 255 };
            break;
        case ANIM_FOUNTAIN:
            o = Vector3{ dx*r*k*s*1.5f, (4*k - 5*k*k)*s*(0.7f + q*0.5f), dz*r*k*s*1.5f };
            size = s*0.25f;
            alpha = 1 - k;
            break;
        case ANIM_FALL:
            o = Vector3{ dx*r*3*s + sinf(t*2 + q*6)*0.2f, -k*4*s, dz*r*3*s };
            size = s*0.25f;
            break;
        case ANIM_ORBIT:
            o = Vector3{ cosf(a + t*1.5f)*s, (q - 0.5f)*s + sinf(t*2 + a)*0.2f, sinf(a + t*1.5f)*s };
            size = s*0.3f;
            alpha = 1;
            break;
        case ANIM_BURST:
        {
            float out = (1 - (1 - k)*(1 - k))*2*s;
            float y = q*2 - 1, h = sqrtf(1 - y*y);
            o = Vector3{ dx*h*out, y*out, dz*h*out };
            size = s*0.4f;
            alpha = 1 - k;
        }
        break;
        }
        DrawBillboard(cam, tex, Vector3Add(e->pos, o), size, Fade(c, alpha));
    }
}

// рисовать в BeginMode3D после всего непрозрачного
static void DrawEmitters(const Particles *p, Camera3D cam, bool building)
{
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    for (int i = 0; i < p->count; i++)
    {
        int tex = FindTex(p, p->list[i].tex);
        if (tex < 0) continue;
        if (p->list[i].anim == ANIM_FIRE) BeginBlendMode(BLEND_ADDITIVE);
        DrawEmitter(&p->list[i], p->tex[tex], cam, i + 1);
        if (p->list[i].anim == ANIM_FIRE) EndBlendMode();
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();

    if (building)
        for (int i = 0; i < p->count; i++)
            DrawSphereWires(p->list[i].pos, 0.2f, 4, 6, i == p->selected ? YELLOW : SKYBLUE);
}

static void DrawEmitterUI(const Particles *p, Font font)
{
    DrawTextEx(font, "P партикл  V анимация  F картинка  -/= размер", Vector2{ 20, 152 }, 20, 1, RAYWHITE);
    if (p->selected < 0) return;
    const Emitter *e = &p->list[p->selected];
    DrawTextEx(font, TextFormat("Анимация: %s   Картинка: %s   Размер: %.2f",
                                ANIM_NAMES[e->anim], e->tex, e->size),
               Vector2{ 20, 176 }, 20, 1, SKYBLUE);
}

// дым из ствола, рисуется поверх оружия в координатах 640x360
static void GunSmoke(Particles *p, Vector2 muzzle, bool emit)
{
    float dt = fminf(GetFrameTime(), 0.05f);
    int tex = FindTex(p, "smoke.png");
    if (tex < 0) return;

    p->puffTimer -= dt;
    if (emit && p->puffTimer <= 0)
        for (int i = 0; i < MAX_PUFFS; i++)
            if (p->puffs[i].age <= 0)
            {
                p->puffs[i] = Puff{ muzzle, 0.001f, (float)GetRandomValue(0, 359),
                                    (float)GetRandomValue(-12, 12) };
                p->puffTimer = 0.07f;
                break;
            }

    Texture2D t = p->tex[tex];
    for (int i = 0; i < MAX_PUFFS; i++)
    {
        Puff *f = &p->puffs[i];
        if (f->age <= 0) continue;
        f->age += dt;
        float k = f->age/1.5f;
        if (k >= 1) { f->age = 0; continue; }
        f->pos.x += f->drift*dt;
        f->pos.y -= 45.0f*dt;
        float w = 18.0f + 70.0f*k, h = w*t.height/t.width;
        DrawTexturePro(t, Rectangle{ 0, 0, (float)t.width, (float)t.height },
                       Rectangle{ f->pos.x, f->pos.y, w, h }, Vector2{ w/2, h/2 },
                       f->rot + f->drift*f->age*3, Fade(WHITE, 0.8f*(1 - k)));
    }
}

static void UnloadParticles(Particles *p)
{
    for (int i = 0; i < p->texCount; i++) UnloadTexture(p->tex[i]);
}

#endif