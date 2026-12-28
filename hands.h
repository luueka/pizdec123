#ifndef HANDS_H
#define HANDS_H

#include "raylib.h"
#include "raymath.h"
#include <math.h>

#define HAND_HEIGHT   190.0f
#define HAND_SPREAD   175.0f
#define HAND_SINK      24.0f

// где в left_arm.png находится кулак (доли ширины и высоты картинки). ПОДКРУТИ
#define HELD_X         0.65f
#define HELD_Y         0.25f
#define HELD_SIZE     48.0f

typedef struct {
    Texture2D left, right;
    float time;
    float phase;
    float walk;
    Vector2 sway;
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

static void DrawArm(const Hands *h, Texture2D tex, float side, Color tint, Texture2D held)
{
    float t = h->time;
    float offset = (side > 0) ? 0.7f : 0.0f;

    float x = sinf(t*0.9f + offset)*1.5f;
    float y = sinf(t*1.8f + offset)*3.0f;

    x += sinf(t*13.0f + side*2.0f)*sinf(t*7.3f)*0.6f;
    y += sinf(t*11.0f + side)*sinf(t*5.1f)*0.6f;

    x += sinf(h->phase)*9.0f*h->walk;
    y += fabsf(cosf(h->phase))*9.0f*h->walk;

    x += h->sway.x;
    y += h->sway.y;

    float scale = HAND_HEIGHT/tex.height;
    float w = tex.width*scale;

    Rectangle src = { 0, 0, (float)tex.width, (float)tex.height };
    Rectangle dst = { 320.0f + side*HAND_SPREAD + x, 360.0f + HAND_SINK + y,
                      w, HAND_HEIGHT };
    Vector2 origin = { w/2, HAND_HEIGHT };
    float angle = sinf(t*1.3f + offset)*0.8f + h->sway.x*0.15f;

    DrawTexturePro(tex, src, dst, origin, angle, tint);

    if (held.id == 0) return;
    // точка кулака двигается и вращается вместе с рукой
    // (чтобы пальцы были ПОВЕРХ предмета, перенеси этот блок выше отрисовки руки)
    Vector2 local = { HELD_X*w - origin.x, HELD_Y*HAND_HEIGHT - origin.y };
    Vector2 p = Vector2Rotate(local, angle*DEG2RAD);
    float k = HELD_SIZE/(held.width > held.height ? held.width : held.height);
    Rectangle hsrc = { 0, 0, (float)held.width, (float)held.height };
    Rectangle hdst = { dst.x + p.x, dst.y + p.y, held.width*k, held.height*k };
    DrawTexturePro(held, hsrc, hdst, Vector2{ hdst.width/2, hdst.height/2 }, angle, tint);
}

static void DrawArms(const Hands *h, Color tint, Texture2D held, bool rightArm)
{
    DrawArm(h, h->left,  -1.0f, tint, held);
    if (rightArm) DrawArm(h, h->right,  1.0f, tint, Texture2D{});
}

static void UnloadHands(Hands *h)
{
    UnloadTexture(h->left);
    UnloadTexture(h->right);
}

#endif