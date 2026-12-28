#ifndef STATS_H
#define STATS_H

#include <math.h>

struct Stats {
    float hp = 69, maxHp = 100;
    float regen = 2;            // хп в секунду
    float damage = 21;
    float fireRate = 6.7f;
    float reload = 0;           // секунды
    float moveSpeed = 11.5f;    // пока не используется, скорость в player.h
    float projForce = 30;
    float critChance = 0.41f;   // 0..1
    int   luck = 1;
};

static void UpdateStats(Stats *s, float dt) { s->hp = fminf(s->maxHp, s->hp + s->regen*dt); }

#endif