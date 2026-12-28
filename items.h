#ifndef ITEMS_H
#define ITEMS_H

#include "raylib.h"
#include "player.h"
#include "stats.h"

// ===== ВСЕ ПРЕДМЕТЫ ЖИВУТ В ЭТОМ ФАЙЛЕ =====
// Новый предмет: 1) id в enum  2) case в ItemDefaults  3) (по желанию) case в кликах

enum ItemID {
    ITEM_NONE = 0,
    ITEM_STONE,
    ITEM_APPLE,
    ITEM_STICK,
    ITEM_SHOTGUN,
    ITEM_COUNT      // всегда последний
};

struct Item {
    const char *name = "???";
    const char *desc = "";
    const char *texture = "";
    const char *viewModel = "";     // своя картинка в руках (вместо правой руки)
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
    case ITEM_STICK:
        it.name = "Палка";
        it.desc = "Просто палка.";
        it.texture = "items/stick.png";
        it.size = 0.5f;
        break;
    case ITEM_SHOTGUN:
        it.name = "Двустволка";
        it.desc = "ЛКМ - огонь, R - перезарядка.\nВыстрел под ноги подбрасывает.";
        it.texture = FileExists("shotgun.png") ? "shotgun.png" : "items/shotgun.png";
        it.viewModel = "shotgun_arm.png";
        it.maxStack = 1;
        it.size = 0.5f;
        break;
    }
    return it;
}

// Что получает логика клика и что может попросить у инвентаря
struct ItemUse {
    int id;
    Player *player;
    Stats *stats;
    Vector3 eye, look;          // откуда и куда смотрим
    bool consume = false;       // потратить 1 шт
    float throwSpeed = 0;       // > 0: кинуть 1 шт с этой скоростью
    bool shoot = false;         // выстрел из дробовика
};

static void ItemLeftClick(ItemUse &u)
{
    switch (u.id)
    {
    case ITEM_STONE:
        u.throwSpeed = 18.0f;
        break;
    case ITEM_SHOTGUN:
        u.shoot = true;
        break;
    case ITEM_STICK:
        // удар палкой
        break;
    }
}

static void ItemRightClick(ItemUse &u)
{
    switch (u.id)
    {
    case ITEM_APPLE:
        if (u.stats->hp < u.stats->maxHp)
        {
            u.stats->hp = fminf(u.stats->maxHp, u.stats->hp + 20);
            u.consume = true;
        }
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