#ifndef BUILDUI_H
#define BUILDUI_H

#include "scheme.h"
#include "maps.h"

static void DrawBuildUI(const Editor *e, const Particles *p)
{
    const char *tools[3] = { "MOVE", "SIZE", "ROTATE" };
    const char *anims[ANIM_TOTAL] = { "Smoke", "Fire", "Fountain", "Fall", "Orbit", "Burst" };
    float line = SSize() + 2.0f, y = 10;
    auto row = [&](const char *t, Color c) { SText(t, 10, y, c); y += line; };
    row(TextFormat("BUILD %s | map %s | selected %d", tools[e->tool], curMap.c_str(), SelectedCount(e)), YELLOW);
    row("N new  R tool  X delete  Shift+click multi  Shift+drag snap", RAYWHITE);
    row("Ctrl+A all  Ctrl+D copy  Ctrl+G/U group  G save  B place", RAYWHITE);
    row("T stretch  [ ] tile  1-9 material  L lamp  C color", RAYWHITE);
    row("P particle  V anim  F image  -/= size  RMB+WASD/QE fly", RAYWHITE);
    if (p->selected >= 0)
    {
        const Emitter *m = &p->list[p->selected];
        row(TextFormat("%s  %s  %.2f", anims[m->anim], m->tex, m->size), SKYBLUE);
    }

    if (e->structCount > 0) SText("Structures", GetScreenWidth() - 180.0f, 118, RAYWHITE);
    for (int i = 0; i < e->structCount; i++)
    {
        Rectangle r = StructSlot(i);
        DrawRectangleRec(r, Fade(i == e->curStruct ? YELLOW : GRAY, 0.4f));
        SText(GetFileNameWithoutExt(e->structs[i]), r.x + 6, r.y + (r.height - SSize())/2, RAYWHITE);
    }
    for (int i = 0; i < e->matCount; i++)
    {
        Texture2D t = e->mats[i];
        Rectangle r = Slot(i);
        DrawTexturePro(t, Rectangle{ 0, 0, (float)t.width, (float)t.height }, r, Vector2{}, 0, WHITE);
        DrawRectangleLinesEx(r, i == e->curMat ? 3.0f : 1.0f, i == e->curMat ? YELLOW : GRAY);
    }
}

#endif