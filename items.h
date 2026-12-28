#ifndef ITEMS_H
#define ITEMS_H

#include "raylib.h"
#include "player.h"

// ===== ВСЕ ПРЕДМЕТЫ ЖИВУТ В ЭТОМ ФАЙЛЕ =====
// Новый предмет: 1) id в enum  2) case в ItemDefaults  3) (по желанию) case в кликах

enum ItemID {
    ITEM_NONE = 0,
    ITEM_STONE,
    ITEM_APPLE,
    ITEM_TEST,
    ITEM_COUNT      // всегда последний
};

struct Item {
    const char *name = "???";
    const char *desc = "";
    const char *texture = "";
    int   maxStack = 99;
    float size = 0.4f;      // размер в мире (не больше 0.5)
};

static Item ItemDefaults(int id)
{
    Item it;
    switch (id)
    {
    case ITEM_STONE:
        it.name = "Камень";
        it.desc = "Обычный камень.\nЛКМ - швырнуть.";
        it.texture = "items/stone.png";
        break;
    case ITEM_APPLE:
        it.name = "Яблоко";
        it.desc = "Свежее. ПКМ - съесть.";
        it.texture = "items/apple.png";
        it.maxStack = 20;
        it.size = 0.35f;
        break;
    case ITEM_TEST:
        it.name = "teto";
        it.desc = "....";
        it.texture = "items/teto_plush.png";
        it.size = 0.5f;
        break;
    }
    return it;
}

// Что получает логика клика и что может попросить у инвентаря
struct ItemUse {
    int id;
    Player *player;
    Vector3 eye, look;          // откуда и куда смотрим
    bool consume = false;       // потратить 1 шт
    float throwSpeed = 0;       // > 0: кинуть 1 шт с этой скоростью
};

static void ItemLeftClick(ItemUse &u)
{
    switch (u.id)
    {
    case ITEM_STONE:
        u.throwSpeed = 18.0f;
        break;
    case ITEM_TEST:
        // удар палкой
        break;
    }
}

static void ItemRightClick(ItemUse &u)
{
    switch (u.id)
    {
    case ITEM_APPLE:
        u.consume = true;       // тут потом +hp
        break;
    }
}

// Вызывается при подборе
static void OnItemPickup(int id, int count)
{
    (void)id; (void)count;
    // TODO: АЛЕРТ / АНИМАЦИЯ ПОДБОРА СЮДА
}

#endif