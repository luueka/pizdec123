#ifndef EFFECTS_H
#define EFFECTS_H
// Эффекты игрока. Новый эффект: id в enum, имя в FX_NAMES, цвет в FX_COLORS.
// Иконка: effects/<имя>.png

#include <math.h>
#include <string.h>
#include "raylib.h"
#include "rlgl.h"
#include "scheme.h"

enum { FX_BLIND, FX_DRUNK, FX_COUNT };
static const char *FX_NAMES[FX_COUNT] = { "blind", "drunk" };
static const Color FX_COLORS[FX_COUNT] = { DARKGRAY, ORANGE };

struct Effects {
    float left[FX_COUNT];
    Texture2D icon[FX_COUNT];
};

static void LoadEffects(Effects *fx)
{
    for (int i = 0; i < FX_COUNT; i++)
    {
        const char *path = TextFormat("effects/%s.png", FX_NAMES[i]);
        if (FileExists(path)) fx->icon[i] = LoadTexture(path);
    }
}

static int FindEffect(const char *name)
{
    for (int i = 0; i < FX_COUNT; i++)
        if (strcmp(name, FX_NAMES[i]) == 0) return i;
    return -1;
}

static void UpdateEffects(Effects *fx)
{
    for (int i = 0; i < FX_COUNT; i++) fx->left[i] = fmaxf(0.0f, fx->left[i] - GetFrameTime());
}

static void DrawEffectIcons(const Effects *fx)
{
    float ui = UiScale(), size = 40*ui;
    float x = GetScreenWidth() - 16*ui - size, y = 16*ui;
    for (int i = 0; i < FX_COUNT; i++)
    {
        if (fx->left[i] <= 0) continue;
        Texture2D t = fx->icon[i];
        if (t.id)
            DrawTexturePro(t, Rectangle{ 0, 0, (float)t.width, (float)t.height },
                           Rectangle{ x, y, size, size }, Vector2{}, 0, WHITE);
        else        // нет картинки: цветной квадрат с буквой
        {
            DrawRectangle((int)x, (int)y, (int)size, (int)size, FX_COLORS[i]);
            SText(TextFormat("%c", FX_NAMES[i][0] - 32), x + size/2 - 4, y + size/2 - SSize()/2.0f, WHITE);
        }
        const char *time = TextFormat("%d", (int)ceilf(fx->left[i]));
        SText(time, x + (size - SWidth(time))/2, y + size + 2, WHITE);
        x -= size + 8*ui;
    }
}

// чёрный туман: сферы вокруг глаз. Рисовать в BeginMode3D самым последним
static void DrawBlindFog(Vector3 eye)
{
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    for (int i = 0; i < 10; i++)
        DrawSphereEx(eye, 2.0f + i*0.25f, 12, 16, Fade(BLACK, i == 9 ? 1.0f : 0.3f));
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

#endif