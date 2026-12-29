#ifndef HANDS_H
#define HANDS_H

#include "raylib.h"
#include "raymath.h"
#include <math.h>

#define HAND_HEIGHT   190.0f
#define HAND_SPREAD   175.0f
#define HAND_SINK      24.0f

// рука с предметом: left_arm_hold.png / right_arm_hold.png. ПОДКРУТИ
#define HOLD_HEIGHT   170.0f
#define HOLD_MARGIN    20.0f    // отступ от бокового края экрана
#define PALM_X         0.31f    // ладонь на ПРАВОЙ картинке (доли), для левой зеркалится
#define PALM_Y         0.33f
#define HELD_SIZE      56.0f

typedef struct {
    Texture2D left, right;
    Texture2D leftHold, rightHold;
    float time;
    float phase;
    float walk;
    Vector2 sway;
} Hands;

// Обрезает пустые поля и поворачивает картинку так, чтобы предплечье
// выходило из своего угла экрана (side: -1 левый, +1 правый)
static Texture2D LoadHold(const char *path, float side)
{
    Image img = LoadImage(path);
    if (!img.data) return Texture2D{};
    ImageCrop(&img, GetImageAlphaBorder(img, 0.1f));

    float sum = 0;
    int n = 0;
    for (int x = 0; x < img.width; x++)
        if (GetImageColor(img, x, img.height - 1).a > 25) { sum += x; n++; }
    if (n && (sum/n - img.width/2.0f)*side < 0) ImageFlipHorizontal(&img);

    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_POINT);
    return t;
}

static Hands LoadHands(void)
{
    Hands h = { 0 };
    h.left      = LoadTexture("left_arm.png");
    h.right     = LoadTexture("right_arm.png");
    h.leftHold  = LoadHold("left_arm_hold.png",  -1.0f);
    h.rightHold = LoadHold("right_arm_hold.png",  1.0f);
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

// side: -1 левая, +1 правая. item.id == 0: пустая рука, иначе ладонь с предметом
static void DrawArm(const Hands *h, float side, Color tint, Texture2D item)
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

    float angle = sinf(t*1.3f + offset)*0.8f + h->sway.x*0.15f;
    bool hold = item.id != 0;
    Texture2D tex = hold ? (side > 0 ? h->rightHold : h->leftHold)
                         : (side > 0 ? h->right : h->left);
    if (tex.id == 0) return;

    float height = hold ? HOLD_HEIGHT : HAND_HEIGHT;
    float w = tex.width*height/tex.height;
    Rectangle src = { 0, 0, (float)tex.width, (float)tex.height };
    Rectangle dst = { 320.0f + side*HAND_SPREAD + x, 360.0f + HAND_SINK + y, w, height };
    Vector2 origin = { w/2, height };

    if (hold)
    {
        // картинка прижата к своему нижнему углу экрана, чтобы обрез руки был за краем
        dst.x = (side > 0 ? 640.0f - HOLD_MARGIN : HOLD_MARGIN) + x;
        origin.x = side > 0 ? w : 0.0f;
    }

    DrawTexturePro(tex, src, dst, origin, angle, tint);

    if (!hold) return;
    // предмет лежит на ладони и двигается вместе с рукой
    float palmX = side > 0 ? PALM_X : 1.0f - PALM_X;
    Vector2 local = { palmX*w - origin.x, PALM_Y*height - origin.y };
    Vector2 p = Vector2Rotate(local, angle*DEG2RAD);
    float k = HELD_SIZE/(item.width > item.height ? item.width : item.height);
    Rectangle isrc = { 0, 0, (float)item.width, (float)item.height };
    Rectangle idst = { dst.x + p.x, dst.y + p.y, item.width*k, item.height*k };
    DrawTexturePro(item, isrc, idst, Vector2{ idst.width/2, idst.height/2 }, angle, tint);
}

static void UnloadHands(Hands *h)
{
    UnloadTexture(h->left);
    UnloadTexture(h->right);
    UnloadTexture(h->leftHold);
    UnloadTexture(h->rightHold);
}

#endif