// hands.h: руки от первого лица с покачиванием
#ifndef HANDS_H
#define HANDS_H

#include "raylib.h"
#include "raymath.h"
#include <math.h>

// Настройки. Все размеры в пикселях рендер-текстуры 640x360
#define HAND_HEIGHT   190.0f  // высота руки на экране
#define HAND_SPREAD   175.0f  // расстояние от центра экрана до руки
#define HAND_SINK      24.0f  // насколько низ картинки спрятан за краем

typedef struct {
    Texture2D left, right;
    float time;       // общее время
    float phase;      // фаза шага
    float walk;       // 0..1, плавный переход покой/ходьба
    Vector2 sway;     // отставание от мыши
} Hands;

static Hands LoadHands(void)
{
    Hands h = { 0 };
    h.left  = LoadTexture("left_arm.png");
    h.right = LoadTexture("right_arm.png");
    SetTextureFilter(h.left,  TEXTURE_FILTER_POINT);
    SetTextureFilter(h.right, TEXTURE_FILTER_POINT);
    return h;
}

// moving: идёт ли игрок; mouse: GetMouseDelta()
static void UpdateHands(Hands *h, bool moving, Vector2 mouse)
{
    float dt = GetFrameTime();
    h->time += dt;

    h->walk = Lerp(h->walk, moving ? 1.0f : 0.0f, 1.0f - expf(-8.0f*dt));
    h->phase += dt*9.0f*h->walk;

    Vector2 target = {
        Clamp(-mouse.x*0.6f, -18.0f, 18.0f),
        Clamp(-mouse.y*0.4f, -12.0f, 12.0f)
    };
    h->sway = Vector2Lerp(h->sway, target, 1.0f - expf(-10.0f*dt));
}

// side: -1 левая, +1 правая
static void DrawArm(const Hands *h, Texture2D tex, float side, Color tint)
{
    float t = h->time;
    float offset = (side > 0) ? 0.7f : 0.0f;   // руки движутся не синхронно

    // дыхание
    float x = sinf(t*0.9f + offset)*1.5f;
    float y = sinf(t*1.8f + offset)*3.0f;

    // мелкая дрожь из двух несовпадающих волн
    x += sinf(t*13.0f + side*2.0f)*sinf(t*7.3f)*0.6f;
    y += sinf(t*11.0f + side)*sinf(t*5.1f)*0.6f;

    // шаги: траектория дугой
    x += sinf(h->phase)*9.0f*h->walk;
    y += fabsf(cosf(h->phase))*9.0f*h->walk;

    x += h->sway.x;
    y += h->sway.y;

    float scale = HAND_HEIGHT/tex.height;
    float w = tex.width*scale;

    Rectangle src = { 0, 0, (float)tex.width, (float)tex.height };
    Rectangle dst = { 320.0f + side*HAND_SPREAD + x, 360.0f + HAND_SINK + y,
                      w, HAND_HEIGHT };
    Vector2 origin = { w/2, HAND_HEIGHT };     // поворот вокруг низа
    float angle = sinf(t*1.3f + offset)*0.8f + h->sway.x*0.15f;

    DrawTexturePro(tex, src, dst, origin, angle, tint);
}

static void DrawArms(const Hands *h, Color tint)
{
    DrawArm(h, h->left,  -1.0f, tint);
    DrawArm(h, h->right,  1.0f, tint);
}

static void UnloadHands(Hands *h)
{
    UnloadTexture(h->left);
    UnloadTexture(h->right);
}

#endif