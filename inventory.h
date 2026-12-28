#ifndef INVENTORY_H
#define INVENTORY_H

#include <math.h>
#include "raylib.h"
#include "raymath.h"
#include "block.h"
#include "player.h"
#include "items.h"
#include "weapons.h"
#include "ui.h"

#define INV_COLS      5
#define INV_ROWS      6
#define INV_SLOTS     (INV_COLS*INV_ROWS)
#define MAX_DROPS     256
#define THROW_SPEED   8.0f
#define PICKUP_DELAY  0.8f

struct Stack { int id, count; };
struct Drop  { int id, count; Vector3 pos, vel; float delay; int uid; };   // count == 0: пусто; uid — сетевой id (0 у локальных)

struct Inventory {
    Stack slot[INV_SLOTS];
    Drop drops[MAX_DROPS];
    // событие «игрок бросил предмет» для сетевого слоя (см. multiplayer.h)
    bool netThrow;
    int netThrowId, netThrowCount;
    Vector3 netThrowPos, netThrowVel;
    Texture2D tex[ITEM_COUNT];
    Texture2D view[ITEM_COUNT];     // картинки в руках
    Gun gun;
    Font font;
    Shader cutout;          // не рисует прозрачные пиксели у биллбордов
    int selected;
    int dragFrom;
    bool open;
    float useTime;          // секунд с последнего клика, пригодится для анимации
};

static void LoadInventory(Inventory *inv)
{
    for (int id = 1; id < ITEM_COUNT; id++)
    {
        Item it = ItemDefaults(id);
        if (FileExists(it.texture)) inv->tex[id] = LoadTexture(it.texture);
        else        // нет png: цветной квадрат-заглушка
        {
            Image img = GenImageColor(16, 16, ColorFromHSV(id*97.0f, 0.6f, 0.9f));
            inv->tex[id] = LoadTextureFromImage(img);
            UnloadImage(img);
        }
        SetTextureFilter(inv->tex[id], TEXTURE_FILTER_POINT);
        if (FileExists(it.viewModel))
        {
            inv->view[id] = LoadTexture(it.viewModel);
            SetTextureFilter(inv->view[id], TEXTURE_FILTER_POINT);
        }
    }

    // стандартный шрифт raylib не умеет кириллицу
    int cp[95 + 256 + 8], n = 0;
    for (int c = 32; c < 127; c++) cp[n++] = c;
    for (int c = 0x400; c < 0x500; c++) cp[n++] = c;
    // типографские знаки, которые встречаются в интерфейсе: – — • … № →
    const int extra[] = { 0x2013, 0x2014, 0x2022, 0x2026, 0x2116, 0x2192 };
    for (int i = 0; i < 6; i++) cp[n++] = extra[i];
    const char *path = FileExists("font.ttf") ? "font.ttf" : "C:/Windows/Fonts/consola.ttf";
    // 96px — чтобы шрифт оставался чётким в 4K-UI (масштаб до 2x и выше)
    inv->font = FileExists(path) ? LoadFontEx(path, 96, cp, n) : GetFontDefault();

    inv->cutout = LoadShaderFromMemory(nullptr,
        "#version 330\n"
        "in vec2 fragTexCoord; in vec4 fragColor; uniform sampler2D texture0;\n"
        "out vec4 finalColor;\n"
        "void main(){ vec4 c=texture(texture0,fragTexCoord)*fragColor;\n"
        "  if(c.a<0.5) discard; finalColor=c; }\n");

    inv->dragFrom = -1;
    inv->useTime = 100.0f;
}

static void UnloadInventory(Inventory *inv)
{
    for (int id = 1; id < ITEM_COUNT; id++) { UnloadTexture(inv->tex[id]); UnloadTexture(inv->view[id]); }
    if (inv->font.texture.id != GetFontDefault().texture.id) UnloadFont(inv->font);
    UnloadShader(inv->cutout);
}

// Возвращает, сколько НЕ влезло
static int AddItem(Inventory *inv, int id, int count)
{
    int max = ItemDefaults(id).maxStack;
    for (int pass = 0; pass < 2; pass++)        // сначала в стопки, потом в пустые
        for (int i = 0; i < INV_SLOTS && count > 0; i++)
        {
            Stack *s = &inv->slot[i];
            if (pass == 0 ? (s->count == 0 || s->id != id) : s->count != 0) continue;
            int n = max - s->count;
            if (n > count) n = count;
            s->id = id;
            s->count += n;
            count -= n;
        }
    return count;
}

static int CountFit(const Inventory *inv, int id, int count)
{
    int max = ItemDefaults(id).maxStack;
    int room = 0;
    for (int pass = 0; pass < 2 && room < count; pass++)
        for (int i = 0; i < INV_SLOTS && room < count; i++)
        {
            const Stack *s = &inv->slot[i];
            if (pass == 0 ? (s->count == 0 || s->id != id) : s->count != 0) continue;
            room += pass == 0 ? max - s->count : max;
        }
    return room < count ? room : count;
}

static bool SpawnDrop(Inventory *inv, int id, int count, Vector3 pos, Vector3 vel)
{
    for (int i = 0; i < MAX_DROPS; i++)
        if (inv->drops[i].count == 0)
        {
            inv->drops[i] = Drop{ id, count, pos, vel, PICKUP_DELAY, 0 };
            return true;
        }
    return false;
}

static void ThrowFromSlot(Inventory *inv, int i, int count, const Player *p,
                          Vector3 look, float speed)
{
    Stack *s = &inv->slot[i];
    if (s->count == 0) return;
    // спавн внутри тела игрока, чтобы предмет не появился в стене
    Vector3 pos = Vector3Add(p->feet, Vector3{ 0, EYE_HEIGHT - 0.3f, 0 });
    Vector3 vel = Vector3Add(Vector3Scale(look, speed), Vector3{ 0, 2.0f, 0 });
    if (SpawnDrop(inv, s->id, count, pos, vel))
    {
        s->count -= count;
        inv->netThrow = true;
        inv->netThrowId = s->id;
        inv->netThrowCount = count;
        inv->netThrowPos = pos;
        inv->netThrowVel = vel;
    }
}

// Блок, внутри которого точка (с учётом радиуса), или nullptr
static const Block *HitBlock(Vector3 p, float r, const Block *blocks, int count)
{
    for (int i = 0; i < count; i++)
    {
        Vector3 l = ToLocal(&blocks[i], p);
        Vector3 h = Vector3Scale(blocks[i].size, 0.5f);
        if (fabsf(l.x) < h.x + r && fabsf(l.y) < h.y + r - 0.001f &&
            fabsf(l.z) < h.z + r) return &blocks[i];
    }
    return nullptr;
}

static void UpdateDrops(Inventory *inv, const Player *player,
                        const Block *blocks, int count)
{
    float dt = fminf(GetFrameTime(), 0.05f);
    for (int i = 0; i < MAX_DROPS; i++)
    {
        Drop *d = &inv->drops[i];
        if (d->count == 0) continue;
        float r = ItemDefaults(d->id).size*0.5f;
        d->delay -= dt;
        d->vel.y = fmaxf(d->vel.y - GRAVITY*dt, -30.0f);

        int steps = 1 + (int)(Vector3Length(d->vel)*dt/0.1f);
        float h = dt/steps;
        for (int s = 0; s < steps; s++)
        {
            Vector3 side = { Clamp(d->pos.x + d->vel.x*h, -MAP_HALF, MAP_HALF), d->pos.y,
                             Clamp(d->pos.z + d->vel.z*h, -MAP_HALF, MAP_HALF) };
            if (!HitBlock(side, r, blocks, count)) d->pos = side;
            else d->vel.x = d->vel.z = 0;

            Vector3 down = d->pos;
            down.y += d->vel.y*h;
            const Block *b = HitBlock(down, r, blocks, count);
            bool floor = down.y <= r;
            if (!b && !floor) { d->pos = down; continue; }
            if (d->vel.y < 0)       // приземлились
            {
                d->pos.y = b ? b->center.y + b->size.y/2 + r : r;
                float friction = expf(-12.0f*h);
                d->vel.x *= friction;
                d->vel.z *= friction;
            }
            d->vel.y = 0;
        }

        // подбор: наступил на предмет
        float dx = d->pos.x - player->feet.x, dz = d->pos.z - player->feet.z;
        float dy = d->pos.y - player->feet.y;
        float reach = BODY_RADIUS + r;
        if (d->delay > 0 || dx*dx + dz*dz > reach*reach || dy < -0.3f || dy > 1.0f) continue;
        int left = AddItem(inv, d->id, d->count);
        if (left < d->count) OnItemPickup(d->id, d->count - left);
        d->count = left;
    }
}

static void DrawDrops(const Inventory *inv, Camera3D cam)
{
    BeginShaderMode(inv->cutout);
    for (int i = 0; i < MAX_DROPS; i++)
    {
        const Drop *d = &inv->drops[i];
        if (d->count == 0) continue;
        DrawBillboard(cam, inv->tex[d->id], d->pos, ItemDefaults(d->id).size,
                      Color{ 170, 160, 230, 255 });
    }
    EndShaderMode();
}

// ---------- интерфейс ----------

// Масштаб сетки инвентаря. Сетка 5x6 дополнительно вписывается в окно,
// чтобы не обрезаться в окне 1280x720 на 4K-мониторе (на 2160p/2304p влезает и так).
static float InvScale(const Inventory *inv)
{
    float s = UiScale();
    float fit;
    if (inv->open)
        fit = fminf((GetScreenWidth() - 24.0f)/(76.0f*INV_COLS),
                    (GetScreenHeight() - 24.0f)/(76.0f*INV_ROWS));
    else
        fit = fminf((GetScreenWidth() - 16.0f)/(48.0f*INV_COLS + 24.0f),
                    GetScreenHeight()/(48.0f*INV_ROWS + 48.0f));
    if (fit < s) s = fit;
    return s;
}

static Rectangle InvSlot(const Inventory *inv, int i)
{
    float ui = InvScale(inv);
    float s = (inv->open ? 76.0f : 48.0f)*ui;
    float x = 12.0f*ui, y;
    if (inv->open)
    {
        x = (GetScreenWidth() - s*INV_COLS)/2;
        y = (GetScreenHeight() - s*INV_ROWS)/2;
    }
    else    // в углу сетка прижата к низу по последнему занятому ряду
    {
        int last = 0;
        for (int k = 0; k < INV_SLOTS; k++)
            if (inv->slot[k].count || k == inv->selected) last = k;
        y = GetScreenHeight() - 48.0f*ui - s*(last/INV_COLS + 1);
    }
    return Rectangle{ x + (i%INV_COLS)*s, y + (i/INV_COLS)*s, s, s };
}

static int SlotAt(const Inventory *inv, Vector2 m)
{
    for (int i = 0; i < INV_SLOTS; i++)
        if (CheckCollisionPointRec(m, InvSlot(inv, i))) return i;
    return -1;
}

// Всё управление инвентарём. Вызывать только в режиме игры
static void HandleInventory(Inventory *inv, Player *player, Stats *stats, Vector3 look,
                            const Block *blocks, int count,
                            const ShotTarget *targets = nullptr, int targetCount = 0,
                            ShotResult *shotOut = nullptr)
{
    inv->useTime += GetFrameTime();

    if (IsKeyPressed(KEY_GRAVE))        // Ё
    {
        inv->open = !inv->open;
        inv->dragFrom = -1;
        if (inv->open) EnableCursor(); else DisableCursor();
        return;
    }

    if (inv->open)
    {
        int over = SlotAt(inv, GetMousePosition());
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && over >= 0 && inv->slot[over].count)
            inv->dragFrom = over;
        if (!IsMouseButtonReleased(MOUSE_BUTTON_LEFT) || inv->dragFrom < 0) return;

        int from = inv->dragFrom;
        inv->dragFrom = -1;
        if (over < 0)       // вытащил за пределы сетки: выкинуть всю стопку
        {
            ThrowFromSlot(inv, from, inv->slot[from].count, player, look, THROW_SPEED);
            return;
        }
        inv->selected = over;
        if (over == from) return;
        Stack *a = &inv->slot[from], *b = &inv->slot[over];
        if (b->count && a->id == b->id)         // слить стопки
        {
            int n = ItemDefaults(a->id).maxStack - b->count;
            if (n > a->count) n = a->count;
            b->count += n;
            a->count -= n;
        }
        else { Stack t = *a; *a = *b; *b = t; } // поменять местами
        return;
    }

    // колесо: следующий / предыдущий занятый слот
    float wheel = GetMouseWheelMove();
    if (wheel != 0)
    {
        int dir = wheel > 0 ? -1 : 1;
        for (int k = 1; k <= INV_SLOTS; k++)
        {
            int i = (inv->selected + dir*k + INV_SLOTS)%INV_SLOTS;
            if (inv->slot[i].count) { inv->selected = i; break; }
        }
    }

    Stack *s = &inv->slot[inv->selected];
    if (s->count == 0) return;

    if (IsKeyPressed(KEY_Q))        // Q: кинуть 1, Ctrl+Q: всю стопку
    {
        int n = IsKeyDown(KEY_LEFT_CONTROL) ? s->count : 1;
        ThrowFromSlot(inv, inv->selected, n, player, look, THROW_SPEED);
        return;
    }

    bool left = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    bool right = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    if (!left && !right) return;

    ItemUse u = { s->id, player, stats, Vector3Add(player->feet, Vector3{ 0, EYE_HEIGHT, 0 }), look };
    if (left) ItemLeftClick(u); else ItemRightClick(u);
    inv->useTime = 0;
    if (u.shoot) FireShotgun(&inv->gun, player, u.eye, look, blocks, count, targets, targetCount, shotOut);
    if (u.throwSpeed > 0) ThrowFromSlot(inv, inv->selected, 1, player, look, u.throwSpeed);
    else if (u.consume) s->count--;
}

static void UpdateInventory(Inventory *inv, Player *player, Stats *stats, Vector3 look,
                            const Block *blocks, int count,
                            const ShotTarget *targets = nullptr, int targetCount = 0,
                            ShotResult *shotOut = nullptr)
{
    HandleInventory(inv, player, stats, look, blocks, count, targets, targetCount, shotOut);
}

// Картинка оружия в руках (id == 0, если у предмета её нет)
static Texture2D ViewTexture(const Inventory *inv)
{
    Stack s = inv->slot[inv->selected];
    return s.count ? inv->view[s.id] : Texture2D{};
}

// Текстура предмета в руке (пустая, если слот пуст)
static Texture2D HeldTexture(const Inventory *inv)
{
    Stack s = inv->slot[inv->selected];
    return s.count && !inv->view[s.id].id ? inv->tex[s.id] : Texture2D{};
}

static void DrawStack(const Inventory *inv, Stack s, Rectangle r)
{
    Texture2D t = inv->tex[s.id];
    float pad = r.width*0.08f;
    float k = (r.width - pad*2)/(t.width > t.height ? t.width : t.height);
    DrawTextureEx(t, Vector2{ r.x + (r.width - t.width*k)/2,
                              r.y + (r.height - t.height*k)/2 }, 0, k, WHITE);
    if (s.count < 2) return;
    float fs = r.height*0.38f;
    const char *txt = TextFormat("%d", s.count);
    Vector2 size = MeasureTextEx(inv->font, txt, fs, 1);
    Vector2 p = { r.x + r.width - size.x - 2, r.y + r.height - size.y };
    DrawTextEx(inv->font, txt, Vector2{ p.x + 2, p.y + 2 }, fs, 1, BLACK);
    DrawTextEx(inv->font, txt, p, fs, 1, WHITE);
}

static void DrawInventory(const Inventory *inv)
{
    if (inv->open)
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(BLACK, 0.5f));

    for (int i = 0; i < INV_SLOTS; i++)
    {
        Rectangle r = InvSlot(inv, i);
        if (inv->open) DrawRectangleLinesEx(r, 1, Fade(GRAY, 0.5f));
        if (i == inv->selected) DrawRectangleLinesEx(r, 2, YELLOW);
        if (inv->slot[i].count && i != inv->dragFrom) DrawStack(inv, inv->slot[i], r);
    }
    if (!inv->open) return;

    Vector2 m = GetMousePosition();
    if (inv->dragFrom >= 0)
    {
        Rectangle r = InvSlot(inv, inv->dragFrom);
        r.x = m.x - r.width/2;
        r.y = m.y - r.height/2;
        DrawStack(inv, inv->slot[inv->dragFrom], r);
        return;
    }

    int over = SlotAt(inv, m);
    if (over < 0 || inv->slot[over].count == 0) return;
    Item it = ItemDefaults(inv->slot[over].id);
    float ui = InvScale(inv), big = 26*ui, small = 20*ui;
    Vector2 a = MeasureTextEx(inv->font, it.name, big, 1);
    Vector2 b = MeasureTextEx(inv->font, it.desc, small, 1);
    Rectangle box = { m.x + 18*ui, m.y + 18*ui, fmaxf(a.x, b.x) + 20*ui, a.y + b.y + 24*ui };
    box.x = fminf(box.x, GetScreenWidth() - box.width);
    box.y = fminf(box.y, GetScreenHeight() - box.height);
    DrawRectangleRec(box, Fade(BLACK, 0.9f));
    DrawRectangleLinesEx(box, 1, VIOLET);
    DrawTextEx(inv->font, it.name, Vector2{ box.x + 10*ui, box.y + 8*ui }, big, 1, YELLOW);
    DrawTextEx(inv->font, it.desc, Vector2{ box.x + 10*ui, box.y + a.y + 14*ui }, small, 1, RAYWHITE);
}

#endif