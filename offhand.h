#ifndef OFFHAND_H
#define OFFHAND_H

#include "inventory.h"

static Stack offHand = {};      // вторая (левая) рука

static Rectangle OffSlot(const Inventory *inv)
{
    Rectangle r = InvSlot(inv, 0);
    float ui = InvScale(inv);
    if (inv->open) r.x -= r.width + 12*ui;
    else
    {
        r.x += INV_COLS*r.width + 12*ui;
        r.y = GetScreenHeight() - 48*ui - r.height;
    }
    return r;
}

static void SwapOff(Inventory *inv, int i)
{
    Stack t = inv->slot[i];
    inv->slot[i] = offHand;
    offHand = t;
}

// Вызывать ПЕРЕД UpdateInventory
static void UpdateOffHand(Inventory *inv)
{
    Vector2 m = GetMousePosition();
    if (IsKeyPressed(KEY_F) && inv->dragFrom < 0)
    {
        int i = inv->open ? SlotAt(inv, m) : inv->selected;
        if (i >= 0) SwapOff(inv, i);
    }
    // перетащили стопку мышкой в слот второй руки
    if (inv->open && inv->dragFrom >= 0 && IsMouseButtonReleased(MOUSE_BUTTON_LEFT) &&
        CheckCollisionPointRec(m, OffSlot(inv)))
    {
        SwapOff(inv, inv->dragFrom);
        inv->dragFrom = -1;
    }
}

static Texture2D OffTexture(const Inventory *inv)
{
    return offHand.count ? inv->tex[offHand.id] : Texture2D{};
}

static void DrawOffHand(const Inventory *inv)
{
    if (!inv->open && !offHand.count) return;
    Rectangle r = OffSlot(inv);
    DrawRectangleLinesEx(r, 2, SKYBLUE);
    if (offHand.count) DrawStack(inv, offHand, r);
}

#endif