#ifndef MULTIPLAYER_H
#define MULTIPLAYER_H

// Базовый мультиплеер поверх сетевого слоя purr (см. purr_bridge.c).
//
// Что синхронизируется:
//   - игроки: позиция, поворот, здоровье, предмет в руках, патроны/перезарядка;
//   - предметы на земле (inv.drops): хост — источник правды, бросание/подбор идут через него;
//   - выстрелы дробовика: дробь, трассеры и попадания видны всем (friendly fire по игрокам);
//   - урон/убийства: жертва сама применяет урон, все видят сообщение об убийстве.
//
// Управление: F2 — меню сети. В нём можно создать UDP-игру (порт 7777),
// создать комнату с кодом (через relay PurrLay) или подключиться по адресу/коду.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include "raylib.h"
#include "raymath.h"
#include "player.h"
#include "stats.h"
#include "inventory.h"
#include "ui.h"
#include "purr_bridge.h"
#include "ragdoll.h"

#define MP_MAX_PLAYERS      16
#define MP_DEFAULT_PORT     7777
#define MP_PROTOCOL         3
#define MP_MAGIC            0x4D503334u   // "MP34"
#define MP_STATE_INTERVAL   0.05f         // 20 Гц: состояние клиента -> хост
#define MP_SNAP_INTERVAL    0.05f         // 20 Гц: снапшот мира -> клиенты
#define MP_HELLO_INTERVAL   0.20f
#define MP_PLAYER_TIMEOUT   5.0f          // хост забывает молчащего клиента
#define MP_HOST_TIMEOUT     6.0f          // клиент считает, что связь с хостом потеряна
#define MP_JOIN_TIMEOUT     10.0f         // UDP: ждём ответ хоста
#define MP_JOIN_TIMEOUT_ROOM 30.0f        // комната: relay + P2P рукопожатие идут дольше
#define MP_PACKET_MAX       1200
#define MP_BILLBOARD_HEIGHT 1.8f
#define MP_PELLET_DAMAGE    10.0f         // урон одной дробинки по игроку (10 дробин = 100)
#define MP_PLAYER_RADIUS    0.45f         // радиус попадания дроби по игроку
#define MP_MAX_SHOTS        32
#define MP_SHOT_LIFE        2.2f          // сколько живут маркеры попаданий
#define MP_SHOT_TRACER      0.12f
#define MP_SHOT_FLY         0.09f
#define MP_DROPS_PER_PKT    60            // 60 * 19 байт + 11 = 1151 < 1200

enum MpMode { MP_OFFLINE = 0, MP_HOST, MP_CLIENT };
enum MpLink { MP_LINK_NONE = 0, MP_LINK_UDP, MP_LINK_ROOM };
enum MpPacket {
    MP_PKT_HELLO = 1,
    MP_PKT_WELCOME = 2,
    MP_PKT_STATE = 3,
    MP_PKT_SNAPSHOT = 4,
    MP_PKT_SHOT = 5,
    MP_PKT_HIT = 6,
    MP_PKT_DEATH = 7,
    MP_PKT_DROPS = 8,
    MP_PKT_PICKUP_REQ = 9,
    MP_PKT_PICKUP_GRANT = 10,
    MP_PKT_THROW = 11
};

struct MpPlayer {
    bool active;
    Vector3 pos;        // последняя известная позиция ног
    Vector3 render;     // сглаженная позиция для отрисовки
    float yaw;
    float hp, maxHp;
    float reload;
    uint8_t held;       // id предмета в руках (0 — пусто)
    uint8_t ammo;
    uint8_t down, carry;
    float lastSeen;     // GetTime() последнего обновления
};

struct MpShotFx {
    bool active;
    int count;
    float age;
    Vector3 origin, look;
    Vector3 end[SG_PELLETS];
    uint8_t hit[SG_PELLETS];
};

struct Multiplayer {
    MpMode mode;
    MpLink link;
    bool connected;          // клиент: получил WELCOME
    uint8_t myId;            // хост = 1, клиент = выданный сервером id
    uint32_t hostPeer;       // клиент: токен хоста, от которого принят WELCOME
    uint32_t peerOf[MP_MAX_PLAYERS];
    MpPlayer players[MP_MAX_PLAYERS];

    float stateTimer;
    float snapshotTimer;
    float helloTimer;
    float connectStart;
    float lastHostPacket;

    char roomCode[16];
    char joinTarget[96];
    char status[256];
    bool statusError;

    // меню (F2)
    bool menuOpen;
    char input[96];

    // эффекты выстрелов других игроков
    MpShotFx shots[MP_MAX_SHOTS];
    int shotCursor;

    // урон и сообщения
    float hurtFlash;
    char killMsg[128];
    float killMsgTime;

    // предметы на земле (хост — источник правды)
    uint16_t nextDropUid;
    uint16_t dropSeqCounter;
    uint16_t dropSeq;           // клиент: номер собираемого снапшота
    uint8_t dropChunksGot;
    uint8_t dropChunksTotal;
    uint8_t dropRecvChunks;
    Drop dropAssem[MAX_DROPS];
    float pickupTimer;
};

// ---------------------------------------------------------------- упаковка

static void MpPutU8(uint8_t *b, int *at, uint8_t v) { b[(*at)++] = v; }

static void MpPutU16(uint8_t *b, int *at, uint16_t v)
{
    b[(*at)++] = (uint8_t)(v & 0xFF);
    b[(*at)++] = (uint8_t)((v >> 8) & 0xFF);
}

static void MpPutI16(uint8_t *b, int *at, int v)
{
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    MpPutU16(b, at, (uint16_t)(v & 0xFFFF));
}

static void MpPutU32(uint8_t *b, int *at, uint32_t v)
{
    b[(*at)++] = (uint8_t)(v & 0xFF);
    b[(*at)++] = (uint8_t)((v >> 8) & 0xFF);
    b[(*at)++] = (uint8_t)((v >> 16) & 0xFF);
    b[(*at)++] = (uint8_t)((v >> 24) & 0xFF);
}

static void MpPutF32(uint8_t *b, int *at, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    MpPutU32(b, at, u);
}

static bool MpGetU8(const uint8_t *b, int size, int *at, uint8_t *out)
{
    if (*at + 1 > size) return false;
    *out = b[(*at)++];
    return true;
}

static bool MpGetU16(const uint8_t *b, int size, int *at, uint16_t *out)
{
    if (*at + 2 > size) return false;
    *out = (uint16_t)((uint16_t)b[*at] | ((uint16_t)b[*at + 1] << 8));
    *at += 2;
    return true;
}

static bool MpGetI16(const uint8_t *b, int size, int *at, int *out)
{
    uint16_t u;
    if (!MpGetU16(b, size, at, &u)) return false;
    *out = (int)(int16_t)u;
    return true;
}

static bool MpGetU32(const uint8_t *b, int size, int *at, uint32_t *out)
{
    if (*at + 4 > size) return false;
    *out = (uint32_t)b[*at] | ((uint32_t)b[*at + 1] << 8) |
           ((uint32_t)b[*at + 2] << 16) | ((uint32_t)b[*at + 3] << 24);
    *at += 4;
    return true;
}

static bool MpGetF32(const uint8_t *b, int size, int *at, float *out)
{
    uint32_t u;
    if (!MpGetU32(b, size, at, &u)) return false;
    memcpy(out, &u, 4);
    return true;
}

static int MpHeader(uint8_t *b, uint8_t type)
{
    int at = 0;
    MpPutU32(b, &at, MP_MAGIC);
    MpPutU8(b, &at, type);
    MpPutU8(b, &at, MP_PROTOCOL);
    return at;
}

// Возвращает тип пакета или 0, если это не наш пакет.
static int MpReadHeader(const uint8_t *b, int size)
{
    if (size < 6) return 0;
    int at = 0;
    uint32_t magic = 0;
    uint8_t type = 0, ver = 0;
    if (!MpGetU32(b, size, &at, &magic) || !MpGetU8(b, size, &at, &type) || !MpGetU8(b, size, &at, &ver)) return 0;
    if (magic != MP_MAGIC || ver != MP_PROTOCOL) return 0;
    if (type < MP_PKT_HELLO || type > MP_PKT_THROW) return 0;
    return type;
}

static Vector3 MpClampPos(float x, float y, float z)
{
    if (!isfinite(x)) x = 0.0f;
    if (!isfinite(y)) y = 0.0f;
    if (!isfinite(z)) z = 0.0f;
    return Vector3{ Clamp(x, -MAP_HALF, MAP_HALF), Clamp(y, -10.0f, 100.0f), Clamp(z, -MAP_HALF, MAP_HALF) };
}

static float MpFinite(float v, float def)
{
    return isfinite(v) ? v : def;
}

// ---------------------------------------------------------------- служебное

// Тот же масштаб, что и у остального UI: зависит от монитора, а не от окна.
static float MpUiScale(void) { return UiScale(); }

static void MpSetStatus(Multiplayer *m, bool error, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(m->status, sizeof m->status, fmt, args);
    va_end(args);
    m->statusError = error;
}

static int MpPlayerCount(const Multiplayer *m)
{
    if (m->mode == MP_OFFLINE) return 1;
    int count = 1;      // этот игрок
    for (int i = 1; i < MP_MAX_PLAYERS; i++)
        if (i != m->myId && m->players[i].active) count++;
    return count;
}

static void MpClearPlayers(Multiplayer *m)
{
    memset(m->players, 0, sizeof m->players);
    memset(m->peerOf, 0, sizeof m->peerOf);
    for (int i = 0; i < MP_MAX_PLAYERS; i++) m->players[i].maxHp = 100.0f;
}

// Закрыть транспорт и выйти в офлайн, оставив status нетронутым.
static void MpShutdown(Multiplayer *m)
{
    purr_mp_close();
    m->mode = MP_OFFLINE;
    m->link = MP_LINK_NONE;
    m->connected = false;
    m->myId = 0;
    m->hostPeer = 0;
    m->roomCode[0] = '\0';
    m->nextDropUid = 1;
    m->dropSeqCounter = 0;
    m->dropSeq = 0;
    m->dropChunksGot = 0;
    m->dropChunksTotal = 0;
    m->dropRecvChunks = 0;
    memset(m->dropAssem, 0, sizeof m->dropAssem);
    memset(m->shots, 0, sizeof m->shots);
    m->shotCursor = 0;
    m->hurtFlash = 0.0f; me.carrying = me.carriedBy = 0;
    m->pickupTimer = 0.0f;
    MpClearPlayers(m);
}

static void MpStop(Multiplayer *m, const char *status)
{
    MpShutdown(m);
    if (status) MpSetStatus(m, false, "%s", status);
}

static bool MpIsRoomCodeChar(char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    return strchr(PURR_ROOM_CODE_LETTERS, c) != NULL;
}

// Ровно 6 символов алфавита кодов комнат (без 0/O/1/I) и без точки/двоеточия.
static bool MpLooksLikeRoomCode(const char *text)
{
    int n = 0;
    for (const char *c = text; *c; c++)
    {
        if (*c == ' ') continue;
        if (!MpIsRoomCodeChar(*c) || ++n > PURR_ROOM_CODE_LENGTH) return false;
    }
    return n == PURR_ROOM_CODE_LENGTH;
}

static void MpTrimCopy(char *out, size_t cap, const char *in)
{
    while (*in == ' ' || *in == '\t') in++;
    size_t n = strlen(in);
    while (n > 0 && (in[n - 1] == ' ' || in[n - 1] == '\t' || in[n - 1] == '\r' || in[n - 1] == '\n')) n--;
    if (n >= cap) n = cap - 1;
    memcpy(out, in, n);
    out[n] = '\0';
}

// ---------------------------------------------------------------- действия

static void MpHost(Multiplayer *m, bool room, uint16_t port)
{
    MpShutdown(m);
    bool ok = room ? purr_mp_room_host() != 0 : purr_mp_udp_host(port) != 0;
    if (!ok)
    {
        MpSetStatus(m, true, room ? "Не удалось открыть комнату (relay недоступен)" :
                                    "Не удалось открыть порт %u", (unsigned)port);
        return;
    }
    m->mode = MP_HOST;
    m->link = room ? MP_LINK_ROOM : MP_LINK_UDP;
    m->myId = 1;
    m->players[1].active = true;
    m->players[1].hp = m->players[1].maxHp = 100.0f;
    m->nextDropUid = 1;
    m->snapshotTimer = 0.0f;
    if (room) MpSetStatus(m, false, "Комната создаётся...");
    else      MpSetStatus(m, false, "Вы хост. Ждём игроков...");
}

static void MpJoin(Multiplayer *m, const char *raw)
{
    char text[96];
    MpTrimCopy(text, sizeof text, raw);
    if (!text[0]) { MpSetStatus(m, true, "Введите IP:порт или код комнаты"); return; }

    MpShutdown(m);
    bool room = MpLooksLikeRoomCode(text);
    bool ok;
    if (room)
    {
        char code[16]; int n = 0;
        for (const char *c = text; *c && n < 15; c++) if (*c != ' ') code[n++] = *c;
        code[n] = '\0';
        ok = purr_mp_room_join(code) != 0;
    }
    else ok = purr_mp_udp_join(text, MP_DEFAULT_PORT) != 0;

    if (!ok)
    {
        MpSetStatus(m, true, room ? "Неверный код комнаты" : "Неверный адрес (пример: 127.0.0.1:7777)");
        return;
    }
    m->mode = MP_CLIENT;
    m->link = room ? MP_LINK_ROOM : MP_LINK_UDP;
    m->connected = false;
    m->myId = 0;
    m->hostPeer = 0;
    m->connectStart = (float)GetTime();
    m->helloTimer = 0.0f;
    m->lastHostPacket = 0.0f;
    MpTrimCopy(m->joinTarget, sizeof m->joinTarget, text);
    MpSetStatus(m, false, room ? "Вход в комнату %s..." : "Подключение к %s...", text);
    if (m->link == MP_LINK_ROOM)
    {
        char code[16]; int n = 0;
        for (const char *c = text; *c && n < 15; c++) if (*c != ' ') code[n++] = *c;
        code[n] = '\0';
        snprintf(m->joinTarget, sizeof m->joinTarget, "%s", code);
    }
}

// ---------------------------------------------------------------- пакеты: игроки

// Состояние одного игрока: id, pos(3f), yaw(f), hp(f), held(u8), ammo(u8), reload(f) = 27 байт.
static void MpPutPlayerState(uint8_t *b, int *at, uint8_t id, const MpPlayer *p)
{
    MpPutU8(b, at, id);
    MpPutF32(b, at, p->pos.x);
    MpPutF32(b, at, p->pos.y);
    MpPutF32(b, at, p->pos.z);
    MpPutF32(b, at, p->yaw);
    MpPutF32(b, at, p->hp);
    MpPutU8(b, at, p->held);
    MpPutU8(b, at, p->ammo);
    MpPutF32(b, at, p->reload); MpPutU8(b, at, p->down); MpPutU8(b, at, p->carry);
}

static bool MpGetPlayerState(const uint8_t *b, int size, int *at, uint8_t *id, MpPlayer *p)
{
    float x, y, z, yaw, hp, reload;
    uint8_t held, ammo;
    if (!MpGetU8(b, size, at, id) ||
        !MpGetF32(b, size, at, &x) || !MpGetF32(b, size, at, &y) || !MpGetF32(b, size, at, &z) ||
        !MpGetF32(b, size, at, &yaw) || !MpGetF32(b, size, at, &hp) ||
        !MpGetU8(b, size, at, &held) || !MpGetU8(b, size, at, &ammo) ||
        !MpGetF32(b, size, at, &reload)) return false;
    p->pos = MpClampPos(x, y, z);
    p->yaw = MpFinite(yaw, 0.0f);
    p->hp = Clamp(MpFinite(hp, 100.0f), 0.0f, 1000.0f);
    p->held = held < ITEM_COUNT ? held : 0;
    p->ammo = ammo;
    p->reload = Clamp(MpFinite(reload, 0.0f), 0.0f, 60.0f);
    if (!MpGetU8(b, size, at, &p->down) || !MpGetU8(b, size, at, &p->carry)) return false;
    if (p->carry >= MP_MAX_PLAYERS) p->carry = 0;
    return true;
}

static void MpSendHello(const Multiplayer *m)
{
    (void)m;
    uint8_t buf[16];
    int at = MpHeader(buf, MP_PKT_HELLO);
    purr_mp_send(0, buf, (uint32_t)at);
}

static void MpSendWelcome(const Multiplayer *m, uint32_t peer, uint8_t id)
{
    (void)m;
    uint8_t buf[16];
    int at = MpHeader(buf, MP_PKT_WELCOME);
    MpPutU8(buf, &at, id);
    purr_mp_send(peer, buf, (uint32_t)at);
}

static void MpSendState(const Multiplayer *m, const MpPlayer *self)
{
    uint8_t buf[64];
    int at = MpHeader(buf, MP_PKT_STATE);
    MpPutPlayerState(buf, &at, m->myId, self);
    purr_mp_send(0, buf, (uint32_t)at);
}

static void MpSendSnapshot(const Multiplayer *m)
{
    uint8_t buf[MP_PACKET_MAX];
    int at = MpHeader(buf, MP_PKT_SNAPSHOT);
    int countAt = at;
    MpPutU8(buf, &at, 0);
    int count = 0;
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
    {
        const MpPlayer *p = &m->players[id];
        if (!p->active) continue;
        MpPutPlayerState(buf, &at, (uint8_t)id, p);
        count++;
    }
    buf[countAt] = (uint8_t)count;
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
        if (m->players[id].active && m->peerOf[id])
            purr_mp_send(m->peerOf[id], buf, (uint32_t)at);
}

static uint8_t MpIdForPeer(const Multiplayer *m, uint32_t peer)
{
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
        if (m->players[id].active && m->peerOf[id] == peer) return (uint8_t)id;
    return 0;
}

static void MpHandleHello(Multiplayer *m, uint32_t peer, float now)
{
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
        if (m->players[id].active && m->peerOf[id] == peer)
        {
            MpSendWelcome(m, peer, (uint8_t)id);
            return;
        }
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
    {
        if (m->players[id].active) continue;
        MpPlayer *p = &m->players[id];
        Vector3 hostPos = m->players[m->myId].pos;
        Vector3 spawn = { hostPos.x + ((id & 1) ? 1.0f : -1.0f), hostPos.y, hostPos.z + 1.0f };
        spawn = MpClampPos(spawn.x, spawn.y, spawn.z);
        p->active = true;
        p->pos = spawn;
        p->render = spawn;
        p->yaw = 0.0f;
        p->hp = p->maxHp = 100.0f;
        p->held = 0;
        p->ammo = 0; p->down = p->carry = 0;
        p->reload = 0.0f;
        p->lastSeen = now;
        m->peerOf[id] = peer;
        MpSendWelcome(m, peer, (uint8_t)id);
        MpSendSnapshot(m);
        MpSetStatus(m, false, "Игрок подключился (%d в игре)", MpPlayerCount(m));
        return;
    }
    MpSendWelcome(m, peer, 255);   // сервер заполнен
}

static void MpHandleState(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, float now)
{
    int at = 6;
    uint8_t id = 0;
    MpPlayer tmp;
    memset(&tmp, 0, sizeof tmp);
    if (!MpGetPlayerState(buf, size, &at, &id, &tmp)) return;
    if (id < 2 || id >= MP_MAX_PLAYERS) return;
    MpPlayer *p = &m->players[id];
    if (!p->active || m->peerOf[id] != peer) return;
    p->pos = tmp.pos;
    p->yaw = tmp.yaw;
    p->hp = tmp.hp;
    p->held = tmp.held;
    p->ammo = tmp.ammo;
    p->reload = tmp.reload; p->down = tmp.down; p->carry = tmp.carry;
    p->lastSeen = now;
}

static void MpHandleWelcome(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, float now)
{
    int at = 6;
    uint8_t id = 0;
    if (!MpGetU8(buf, size, &at, &id)) return;
    if (m->hostPeer && m->hostPeer != peer) return;
    if (id == 255)
    {
        MpShutdown(m);
        MpSetStatus(m, true, "Сервер заполнен");
        return;
    }
    if (id < 1 || id >= MP_MAX_PLAYERS) return;
    if (m->connected) return;   // повторный WELCOME
    m->hostPeer = peer;
    m->connected = true;
    m->myId = id;
    MpClearPlayers(m);
    m->lastHostPacket = now;
    m->stateTimer = 0.0f;
    m->pickupTimer = 0.0f;
    MpSetStatus(m, false, "Подключено!");
}

static void MpHandleSnapshot(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, float now)
{
    if (!m->connected || peer != m->hostPeer) return;
    int at = 6;
    uint8_t count = 0;
    if (!MpGetU8(buf, size, &at, &count)) return;

    bool seen[MP_MAX_PLAYERS] = { false };
    for (int i = 0; i < count; i++)
    {
        uint8_t id = 0;
        MpPlayer tmp;
        memset(&tmp, 0, sizeof tmp);
        if (!MpGetPlayerState(buf, size, &at, &id, &tmp)) return;   // битый пакет — отбрасываем
        if (id == 0 || id >= MP_MAX_PLAYERS) continue;
        if (id == m->myId) continue;
        seen[id] = true;
        MpPlayer *p = &m->players[id];
        if (!p->active)
        {
            p->active = true;
            p->render = tmp.pos;
            p->maxHp = 100.0f;
        }
        p->pos = tmp.pos;
        p->yaw = tmp.yaw;
        p->hp = tmp.hp;
        p->held = tmp.held;
        p->ammo = tmp.ammo;
        p->reload = tmp.reload; p->down = tmp.down; p->carry = tmp.carry;
        p->lastSeen = now;
    }
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
        if (id != m->myId && m->players[id].active && !seen[id]) m->players[id].active = false;
    m->lastHostPacket = now;
}

// ---------------------------------------------------------------- пакеты: выстрелы, урон

static int MpEncodeShot(uint8_t *buf, uint8_t shooterId, const ShotResult *s)
{
    int at = MpHeader(buf, MP_PKT_SHOT);
    MpPutU8(buf, &at, shooterId);
    MpPutF32(buf, &at, s->origin.x);
    MpPutF32(buf, &at, s->origin.y);
    MpPutF32(buf, &at, s->origin.z);
    MpPutF32(buf, &at, s->look.x);
    MpPutF32(buf, &at, s->look.y);
    MpPutF32(buf, &at, s->look.z);
    MpPutU8(buf, &at, (uint8_t)SG_PELLETS);
    for (int i = 0; i < SG_PELLETS; i++)
    {
        MpPutF32(buf, &at, s->end[i].x);
        MpPutF32(buf, &at, s->end[i].y);
        MpPutF32(buf, &at, s->end[i].z);
        MpPutU8(buf, &at, s->hit[i] ? 1 : 0);
    }
    return at;
}

static void MpAddShotFx(Multiplayer *m, const uint8_t *buf, int size)
{
    int at = 6;
    uint8_t shooter = 0, n = 0;
    float ox, oy, oz, lx, ly, lz;
    if (!MpGetU8(buf, size, &at, &shooter) ||
        !MpGetF32(buf, size, &at, &ox) || !MpGetF32(buf, size, &at, &oy) || !MpGetF32(buf, size, &at, &oz) ||
        !MpGetF32(buf, size, &at, &lx) || !MpGetF32(buf, size, &at, &ly) || !MpGetF32(buf, size, &at, &lz) ||
        !MpGetU8(buf, size, &at, &n)) return;
    if (n == 0 || n > SG_PELLETS) return;
    if (size < at + (int)n*13) return;

    MpShotFx fx;
    memset(&fx, 0, sizeof fx);
    fx.active = true;
    fx.count = n;
    fx.age = 0.0f;
    fx.origin = Vector3{ MpFinite(ox, 0.0f), MpFinite(oy, 0.0f), MpFinite(oz, 0.0f) };
    fx.look = Vector3{ MpFinite(lx, 0.0f), MpFinite(ly, 0.0f), MpFinite(lz, -1.0f) };
    if (Vector3Length(fx.look) < 0.001f) fx.look = Vector3{ 0, 0, -1 };
    fx.look = Vector3Normalize(fx.look);
    for (int i = 0; i < n; i++)
    {
        float ex, ey, ez; uint8_t hit = 0;
        if (!MpGetF32(buf, size, &at, &ex) || !MpGetF32(buf, size, &at, &ey) ||
            !MpGetF32(buf, size, &at, &ez) || !MpGetU8(buf, size, &at, &hit)) return;
        fx.end[i] = Vector3{ MpFinite(ex, fx.origin.x), MpFinite(ey, fx.origin.y), MpFinite(ez, fx.origin.z) };
        fx.hit[i] = hit ? 1 : 0;
    }
    m->shots[m->shotCursor] = fx;
    m->shotCursor = (m->shotCursor + 1) % MP_MAX_SHOTS;
}

// Хост получил SHOT от клиента: запомнить отправителя, показать у себя и разослать остальным.
static void MpHandleShotAtHost(Multiplayer *m, uint32_t peer, uint8_t *buf, int size)
{
    if (size < 6 + 1 + 12 + 12 + 1 + 13) return;
    uint8_t sender = MpIdForPeer(m, peer);
    if (!sender) return;
    int n = buf[6 + 1 + 12 + 12];
    if (n == 0 || n > SG_PELLETS) return;
    int need = 6 + 1 + 12 + 12 + 1 + n*13;
    if (size < need) return;
    buf[6] = sender;
    MpAddShotFx(m, buf, need);
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
        if (m->players[id].active && id != sender && m->peerOf[id] && m->peerOf[id] != peer)
            purr_mp_send(m->peerOf[id], buf, (uint32_t)need);
}

// Клиент получил SHOT от хоста (чужой выстрел).
static void MpHandleShotAtClient(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size)
{
    if (!m->connected || peer != m->hostPeer) return;
    if (size < 6 + 1) return;
    uint8_t shooter = buf[6];
    if (shooter == m->myId) return;
    MpAddShotFx(m, buf, size);
}

static void MpPutHit(uint8_t *buf, int *at, uint8_t target, uint8_t byId, float dmg, Vector3 v = Vector3{})
{
    MpPutU8(buf, at, target);
    MpPutU8(buf, at, byId);
    MpPutF32(buf, at, dmg);
    MpPutF32(buf, at, v.x); MpPutF32(buf, at, v.y); MpPutF32(buf, at, v.z);
}

static void MpLocalShotFired(Multiplayer *m, const ShotResult *shot)
{
    if (m->mode == MP_OFFLINE || !shot || !shot->fired) return;

    float dmgByTarget[MP_MAX_PLAYERS] = {};
    for (int i = 0; i < SG_PELLETS; i++)
    {
        int t = shot->hitTag[i];
        if (t > 0 && t < MP_MAX_PLAYERS && t != m->myId) dmgByTarget[t] += MP_PELLET_DAMAGE;
    }

    uint8_t sbuf[MP_PACKET_MAX];
    int sat = MpEncodeShot(sbuf, m->myId, shot);

    if (m->mode == MP_HOST)
    {
        for (int id = 2; id < MP_MAX_PLAYERS; id++)
            if (m->players[id].active && m->peerOf[id]) purr_mp_send(m->peerOf[id], sbuf, (uint32_t)sat);

        for (int id = 2; id < MP_MAX_PLAYERS; id++)
        {
            if (dmgByTarget[id] <= 0 || !m->peerOf[id]) continue;
            uint8_t hbuf[32];
            int at = MpHeader(hbuf, MP_PKT_HIT);
            MpPutHit(hbuf, &at, (uint8_t)id, 1, dmgByTarget[id], Vector3Scale(shot->look, 5.0f));
            purr_mp_send(m->peerOf[id], hbuf, (uint32_t)at);
        }
    }
    else if (m->connected)
    {
        purr_mp_send(0, sbuf, (uint32_t)sat);
        for (int id = 1; id < MP_MAX_PLAYERS; id++)
        {
            if (dmgByTarget[id] <= 0) continue;
            uint8_t hbuf[32];
            int hat = MpHeader(hbuf, MP_PKT_HIT);
            MpPutHit(hbuf, &hat, (uint8_t)id, m->myId, dmgByTarget[id], Vector3Scale(shot->look, 5.0f));
            purr_mp_send(0, hbuf, (uint32_t)hat);
        }
    }
}

static void MpSendDeath(Multiplayer *m, uint8_t victim, uint8_t byId)
{
    uint8_t buf[16];
    int at = MpHeader(buf, MP_PKT_DEATH);
    MpPutU8(buf, &at, victim);
    MpPutU8(buf, &at, byId);
    if (m->mode == MP_HOST)
    {
        for (int id = 2; id < MP_MAX_PLAYERS; id++)
            if (m->players[id].active && m->peerOf[id]) purr_mp_send(m->peerOf[id], buf, (uint32_t)at);
    }
    else if (m->connected) purr_mp_send(0, buf, (uint32_t)at);
}

static void MpApplyLocalDamage(Multiplayer *m, Player *player, Stats *stats, float dmg, uint8_t byId, Vector3 v)
{
    if (!stats || !player || !isfinite(dmg) || dmg < 0.0f) return;
    if (!(Vector3Length(v) <= 30.0f)) v = Vector3{};
    stats->hp = fmaxf(0.0f, stats->hp - fminf(dmg, 500.0f));
    if (dmg > 0) m->hurtFlash = 0.45f;
    else me.noCarry = 0.5f;         // thrown
    if (!me.down && stats->hp <= 0.0f)
    {
        GoDown(player, false);
        snprintf(m->killMsg, sizeof m->killMsg, "Вас свалил игрок %u", (unsigned)byId);
        m->killMsgTime = 3.0f;
        MpSendDeath(m, m->myId, byId);
    }
    if (me.down) Knock(v);
}

static bool MpGetHit(const uint8_t *b, int size, uint8_t *target, uint8_t *byId, float *dmg, Vector3 *v)
{
    int at = 6;
    return MpGetU8(b, size, &at, target) && MpGetU8(b, size, &at, byId) && MpGetF32(b, size, &at, dmg) &&
           MpGetF32(b, size, &at, &v->x) && MpGetF32(b, size, &at, &v->y) && MpGetF32(b, size, &at, &v->z);
}

static void MpHandleHitAtHost(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size,
                              Player *player, Stats *stats, float now)
{
    (void)now;
    uint8_t target = 0, byId = 0; float dmg = 0; Vector3 v = {};
    uint8_t sender = MpIdForPeer(m, peer);
    if (!sender || !MpGetHit(buf, size, &target, &byId, &dmg, &v)) return;
    if (target == 1) { MpApplyLocalDamage(m, player, stats, dmg, sender, v); return; }
    if (target < 2 || target >= MP_MAX_PLAYERS) return;
    if (!m->players[target].active || !m->peerOf[target]) return;
    uint8_t out[32];
    int oat = MpHeader(out, MP_PKT_HIT);
    MpPutHit(out, &oat, target, sender, dmg, v);
    purr_mp_send(m->peerOf[target], out, (uint32_t)oat);
}

static void MpHandleHitAtClient(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size,
                                Player *player, Stats *stats, float now)
{
    (void)now;
    if (!m->connected || peer != m->hostPeer) return;
    uint8_t target = 0, byId = 0; float dmg = 0; Vector3 v = {};
    if (!MpGetHit(buf, size, &target, &byId, &dmg, &v) || target != m->myId) return;
    MpApplyLocalDamage(m, player, stats, dmg, byId, v);
}

static void MpThrowBody(Multiplayer *m, int target, Vector3 v)
{
    uint8_t out[32];
    int at = MpHeader(out, MP_PKT_HIT);
    MpPutHit(out, &at, (uint8_t)target, m->myId, 0.0f, v);
    if (m->mode == MP_HOST) { if (m->peerOf[target]) purr_mp_send(m->peerOf[target], out, (uint32_t)at); }
    else if (m->connected) purr_mp_send(0, out, (uint32_t)at);
}

static void MpHandleDeathAtHost(Multiplayer *m, uint32_t peer, uint8_t *buf, int size)
{
    if (size < 8) return;
    uint8_t sender = MpIdForPeer(m, peer);
    if (!sender) return;
    uint8_t byId = buf[7];
    buf[6] = sender;
    snprintf(m->killMsg, sizeof m->killMsg, "Игрок %u убит игроком %u", (unsigned)sender, (unsigned)byId);
    m->killMsgTime = 3.0f;
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
        if (m->players[id].active && m->peerOf[id] && m->peerOf[id] != peer)
            purr_mp_send(m->peerOf[id], buf, 8);
}

static void MpHandleDeathAtClient(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size)
{
    if (!m->connected || peer != m->hostPeer || size < 8) return;
    uint8_t victim = buf[6], byId = buf[7];
    if (victim == m->myId) return;      // жертва уже показала «Вас убил ...»
    snprintf(m->killMsg, sizeof m->killMsg, "Игрок %u убит игроком %u", (unsigned)victim, (unsigned)byId);
    m->killMsgTime = 3.0f;
}

// ---------------------------------------------------------------- пакеты: предметы на земле

static void MpPutDrop(uint8_t *b, int *at, const Drop *d)
{
    MpPutU16(b, at, (uint16_t)d->uid);
    MpPutU8(b, at, (uint8_t)d->id);
    MpPutU16(b, at, (uint16_t)Clamp((float)d->count, 0.0f, 65535.0f));
    MpPutI16(b, at, (int)roundf(Clamp(d->pos.x, -20.0f, 20.0f)*1600.0f));
    MpPutI16(b, at, (int)roundf(Clamp(d->pos.y, -20.0f, 20.0f)*1600.0f));
    MpPutI16(b, at, (int)roundf(Clamp(d->pos.z, -20.0f, 20.0f)*1600.0f));
    MpPutI16(b, at, (int)roundf(Clamp(d->vel.x, -60.0f, 60.0f)*500.0f));
    MpPutI16(b, at, (int)roundf(Clamp(d->vel.y, -60.0f, 60.0f)*500.0f));
    MpPutI16(b, at, (int)roundf(Clamp(d->vel.z, -60.0f, 60.0f)*500.0f));
    MpPutU16(b, at, (uint16_t)roundf(Clamp(d->delay, 0.0f, 60.0f)*1000.0f));
}

static bool MpGetDrop(const uint8_t *b, int size, int *at, Drop *d)
{
    uint16_t uid = 0, count = 0, delayMs = 0;
    uint8_t id = 0;
    int px = 0, py = 0, pz = 0, vx = 0, vy = 0, vz = 0;
    if (!MpGetU16(b, size, at, &uid) || !MpGetU8(b, size, at, &id) || !MpGetU16(b, size, at, &count) ||
        !MpGetI16(b, size, at, &px) || !MpGetI16(b, size, at, &py) || !MpGetI16(b, size, at, &pz) ||
        !MpGetI16(b, size, at, &vx) || !MpGetI16(b, size, at, &vy) || !MpGetI16(b, size, at, &vz) ||
        !MpGetU16(b, size, at, &delayMs)) return false;
    d->uid = uid;
    d->id = (id >= 1 && id < ITEM_COUNT) ? id : ITEM_NONE;
    d->count = count;
    d->pos = Vector3{ px/1600.0f, py/1600.0f, pz/1600.0f };
    d->vel = Vector3{ vx/500.0f, vy/500.0f, vz/500.0f };
    d->delay = delayMs/1000.0f;
    return true;
}

// Хост: назначить uid новым дропам и разослать полную таблицу предметов (по частям).
static void MpSendDrops(Multiplayer *m, Inventory *inv)
{
    if (!inv) return;
    for (int i = 0; i < MAX_DROPS; i++)
    {
        Drop *d = &inv->drops[i];
        if (d->count <= 0) { d->uid = 0; continue; }
        if (d->uid == 0)
        {
            d->uid = (int)m->nextDropUid++;
            if (m->nextDropUid == 0) m->nextDropUid = 1;
        }
    }

    int index[MAX_DROPS];
    int n = 0;
    for (int i = 0; i < MAX_DROPS; i++)
        if (inv->drops[i].count > 0) index[n++] = i;

    uint16_t seq = ++m->dropSeqCounter;
    if (seq == 0) seq = ++m->dropSeqCounter;
    int chunks = (n + MP_DROPS_PER_PKT - 1)/MP_DROPS_PER_PKT;
    if (chunks < 1) chunks = 1;

    uint8_t buf[MP_PACKET_MAX];
    for (int c = 0; c < chunks; c++)
    {
        int at = MpHeader(buf, MP_PKT_DROPS);
        MpPutU16(buf, &at, seq);
        MpPutU8(buf, &at, (uint8_t)c);
        MpPutU8(buf, &at, (uint8_t)chunks);
        int countAt = at;
        MpPutU8(buf, &at, 0);
        int cnt = 0;
        for (int k = c*MP_DROPS_PER_PKT; k < n && k < (c + 1)*MP_DROPS_PER_PKT; k++)
        {
            MpPutDrop(buf, &at, &inv->drops[index[k]]);
            cnt++;
        }
        buf[countAt] = (uint8_t)cnt;
        for (int id = 2; id < MP_MAX_PLAYERS; id++)
            if (m->players[id].active && m->peerOf[id]) purr_mp_send(m->peerOf[id], buf, (uint32_t)at);
    }
}

// Клиент: собрать части снапшота предметов и заменить локальную таблицу.
static void MpHandleDrops(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, Inventory *inv, float now)
{
    (void)now;
    if (!m->connected || peer != m->hostPeer || !inv) return;
    int at = 6;
    uint16_t seq = 0;
    uint8_t chunk = 0, total = 0, cnt = 0;
    if (!MpGetU16(buf, size, &at, &seq) || !MpGetU8(buf, size, &at, &chunk) ||
        !MpGetU8(buf, size, &at, &total) || !MpGetU8(buf, size, &at, &cnt)) return;
    if (total == 0 || total > 8 || chunk >= total) return;
    if (seq != m->dropSeq)
    {
        if (m->dropSeq != 0 && (int16_t)(seq - m->dropSeq) < 0) return;   // старый снапшот
        m->dropSeq = seq;
        m->dropChunksGot = 0;
        m->dropChunksTotal = total;
        m->dropRecvChunks = 0;
        memset(m->dropAssem, 0, sizeof m->dropAssem);
    }
    if (m->dropChunksTotal != total) return;

    if (!(m->dropChunksGot & (1u << chunk)))
    {
        int base = chunk*MP_DROPS_PER_PKT;
        for (int i = 0; i < cnt; i++)
        {
            Drop d;
            memset(&d, 0, sizeof d);
            if (!MpGetDrop(buf, size, &at, &d)) return;
            if (base + i < MAX_DROPS && d.count > 0 && d.id >= 1) m->dropAssem[base + i] = d;
        }
        m->dropChunksGot |= (uint8_t)(1u << chunk);
        m->dropRecvChunks++;
    }

    if (m->dropRecvChunks == m->dropChunksTotal)
    {
        memset(inv->drops, 0, sizeof inv->drops);
        for (int i = 0; i < MAX_DROPS; i++)
            if (m->dropAssem[i].count > 0 && m->dropAssem[i].id >= 1) inv->drops[i] = m->dropAssem[i];
    }
}

// Локальный игрок бросил предмет: клиент отправляет событие хосту, хост уже создал дроп локально.
static void MpLocalThrow(Multiplayer *m, Inventory *inv)
{
    if (!inv || !inv->netThrow) return;
    if (m->mode == MP_CLIENT && m->connected)
    {
        uint8_t buf[48];
        int at = MpHeader(buf, MP_PKT_THROW);
        MpPutU8(buf, &at, (uint8_t)inv->netThrowId);
        MpPutU16(buf, &at, (uint16_t)Clamp((float)inv->netThrowCount, 1.0f, 999.0f));
        MpPutF32(buf, &at, inv->netThrowPos.x); MpPutF32(buf, &at, inv->netThrowPos.y); MpPutF32(buf, &at, inv->netThrowPos.z);
        MpPutF32(buf, &at, inv->netThrowVel.x); MpPutF32(buf, &at, inv->netThrowVel.y); MpPutF32(buf, &at, inv->netThrowVel.z);
        purr_mp_send(0, buf, (uint32_t)at);
    }
    inv->netThrow = false;
}

static void MpHandleThrowAtHost(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, Inventory *inv)
{
    if (!inv || size < 6 + 1 + 2 + 24) return;
    if (!MpIdForPeer(m, peer)) return;
    int at = 6;
    uint8_t id = 0; uint16_t count = 0; float x, y, z, vx, vy, vz;
    if (!MpGetU8(buf, size, &at, &id) || !MpGetU16(buf, size, &at, &count) ||
        !MpGetF32(buf, size, &at, &x) || !MpGetF32(buf, size, &at, &y) || !MpGetF32(buf, size, &at, &z) ||
        !MpGetF32(buf, size, &at, &vx) || !MpGetF32(buf, size, &at, &vy) || !MpGetF32(buf, size, &at, &vz)) return;
    if (id < 1 || id >= ITEM_COUNT) return;
    if (count < 1) return;
    if (count > 999) count = 999;
    Vector3 pos = MpClampPos(x, y, z);
    Vector3 vel = { Clamp(MpFinite(vx, 0.0f), -60.0f, 60.0f), Clamp(MpFinite(vy, 0.0f), -60.0f, 60.0f),
                    Clamp(MpFinite(vz, 0.0f), -60.0f, 60.0f) };
    SpawnDrop(inv, id, count, pos, vel);
}

static void MpHandlePickupReqAtHost(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, Inventory *inv)
{
    if (!inv || size < 10) return;
    uint8_t sender = MpIdForPeer(m, peer);
    if (!sender) return;
    int at = 6;
    uint16_t uid = 0, want = 0;
    if (!MpGetU16(buf, size, &at, &uid) || !MpGetU16(buf, size, &at, &want)) return;
    if (uid == 0 || want == 0) return;

    for (int i = 0; i < MAX_DROPS; i++)
    {
        Drop *d = &inv->drops[i];
        if (d->count <= 0 || d->uid != (int)uid) continue;
        if (d->delay > 0.0f) return;
        Vector3 p = m->players[sender].pos;
        float r = ItemDefaults(d->id).size*0.5f;
        float reach = BODY_RADIUS + r + 0.6f;
        float dx = d->pos.x - p.x, dz = d->pos.z - p.z, dy = d->pos.y - p.y;
        if (dx*dx + dz*dz > reach*reach || dy < -0.6f || dy > 1.4f) return;

        int n = (int)want;
        if (n > d->count) n = d->count;
        if (n <= 0) return;
        int itemId = d->id;
        d->count -= n;
        if (d->count <= 0) { d->count = 0; d->uid = 0; }

        uint8_t out[32];
        int oat = MpHeader(out, MP_PKT_PICKUP_GRANT);
        MpPutU16(out, &oat, (uint16_t)uid);
        MpPutU8(out, &oat, (uint8_t)itemId);
        MpPutU16(out, &oat, (uint16_t)n);
        purr_mp_send(peer, out, (uint32_t)oat);
        return;
    }
}

static void MpHandlePickupGrantAtClient(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size, Inventory *inv)
{
    if (!m->connected || peer != m->hostPeer || !inv || size < 11) return;
    int at = 6;
    uint16_t uid = 0, count = 0;
    uint8_t id = 0;
    if (!MpGetU16(buf, size, &at, &uid) || !MpGetU8(buf, size, &at, &id) || !MpGetU16(buf, size, &at, &count)) return;
    if (id < 1 || id >= ITEM_COUNT || count < 1) return;
    for (int i = 0; i < MAX_DROPS; i++)
    {
        Drop *d = &inv->drops[i];
        if (d->count <= 0 || d->uid != (int)uid) continue;
        if (d->count > (int)count) d->count -= (int)count;
        else { d->count = 0; d->uid = 0; }
        break;
    }
    AddItem(inv, id, count);
}

// Клиент сам проверяет, что рядом лежит предмет, и просит его у хоста.
static void MpClientPickups(Multiplayer *m, Inventory *inv, const Player *player, float dt)
{
    m->pickupTimer -= dt;
    if (m->pickupTimer > 0.0f || !inv || me.down) return;
    m->pickupTimer = 0.15f;
    for (int i = 0; i < MAX_DROPS; i++)
    {
        const Drop *d = &inv->drops[i];
        if (d->count <= 0 || d->uid == 0 || d->delay > 0.0f) continue;
        float r = ItemDefaults(d->id).size*0.5f;
        float dx = d->pos.x - player->feet.x, dz = d->pos.z - player->feet.z;
        float dy = d->pos.y - player->feet.y;
        float reach = BODY_RADIUS + r;
        if (dx*dx + dz*dz > reach*reach || dy < -0.3f || dy > 1.0f) continue;
        int want = CountFit(inv, d->id, d->count);
        if (want <= 0) continue;

        uint8_t buf[16];
        int at = MpHeader(buf, MP_PKT_PICKUP_REQ);
        MpPutU16(buf, &at, (uint16_t)d->uid);
        MpPutU16(buf, &at, (uint16_t)want);
        purr_mp_send(0, buf, (uint32_t)at);
        break;
    }
}

// ---------------------------------------------------------------- цели для дроби

// Собрать удалённых игроков как цели для дробовика.
static int MpCollectTargets(const Multiplayer *m, ShotTarget *out, int max)
{
    if (m->mode == MP_OFFLINE) return 0;
    int n = 0;
    for (int id = 1; id < MP_MAX_PLAYERS && n < max; id++)
    {
        if (id == m->myId || !m->players[id].active) continue;
        out[n].feet = m->players[id].pos;
        out[n].radius = m->players[id].down ? 0.7f : MP_PLAYER_RADIUS;
        out[n].height = m->players[id].down ? 0.6f : BODY_HEIGHT;
        out[n].tag = id;
        n++;
    }
    return n;
}

// ---------------------------------------------------------------- обновление сети

static void MpMakeSelfState(const Multiplayer *m, const Inventory *inv, const Stats *stats,
                            Vector3 feet, float yaw, MpPlayer *out)
{
    (void)m;
    memset(out, 0, sizeof *out);
    out->active = true;
    out->pos = feet;
    out->yaw = yaw;
    out->hp = stats ? stats->hp : 100.0f;
    out->maxHp = stats ? stats->maxHp : 100.0f;
    out->down = me.down; out->carry = me.carrying;
    out->reload = inv ? inv->gun.reload : 0.0f;
    out->ammo = inv ? (uint8_t)Clamp((float)inv->gun.ammo, 0.0f, 255.0f) : 0;
    out->held = 0;
    if (inv && inv->slot[inv->selected].count)
    {
        int id = inv->slot[inv->selected].id;
        if (id > 0 && id < ITEM_COUNT) out->held = (uint8_t)id;
    }
}

// Вызывать каждый кадр в игре. player/stats/inv/localYaw — состояние этого игрока.
static void UpdateMultiplayer(Multiplayer *m, Player *player, Stats *stats, Inventory *inv, float localYaw)
{
    float now = (float)GetTime();
    float dt = fminf(GetFrameTime(), 0.05f);

    // таймеры эффектов и сообщений
    m->hurtFlash = fmaxf(0.0f, m->hurtFlash - dt);
    m->killMsgTime = fmaxf(0.0f, m->killMsgTime - dt);
    for (int i = 0; i < MP_MAX_SHOTS; i++)
    {
        MpShotFx *fx = &m->shots[i];
        if (!fx->active) continue;
        fx->age += dt;
        if (fx->age >= MP_SHOT_LIFE) fx->active = false;
    }

    if (m->mode == MP_OFFLINE) return;
    if (!purr_mp_is_open()) { MpShutdown(m); MpSetStatus(m, true, "Сеть недоступна"); return; }

    if (m->link == MP_LINK_ROOM)
    {
        char code[16] = {0};
        purr_mp_room_code(code, sizeof code);
        if (code[0]) snprintf(m->roomCode, sizeof m->roomCode, "%s", code);
        if (purr_mp_failed())
        {
            const char *why = purr_mp_why();
            char msg[220];
            snprintf(msg, sizeof msg, "Комната недоступна%s%s", (why && why[0]) ? ": " : "", why ? why : "");
            MpShutdown(m);
            MpSetStatus(m, true, "%s", msg);
            return;
        }
    }

    // приём всех датаграмм
    uint8_t buf[MP_PACKET_MAX + 16];
    for (int guard = 0; guard < 512; guard++)
    {
        uint32_t peer = 0;
        uint32_t n = purr_mp_receive(&peer, buf, sizeof buf);
        if (!n) break;
        int type = MpReadHeader(buf, (int)n);
        if (!type) continue;
        if (m->mode == MP_HOST)
        {
            if (type == MP_PKT_HELLO) MpHandleHello(m, peer, now);
            else if (type == MP_PKT_STATE) MpHandleState(m, peer, buf, (int)n, now);
            else if (type == MP_PKT_SHOT) MpHandleShotAtHost(m, peer, buf, (int)n);
            else if (type == MP_PKT_HIT) MpHandleHitAtHost(m, peer, buf, (int)n, player, stats, now);
            else if (type == MP_PKT_DEATH) MpHandleDeathAtHost(m, peer, buf, (int)n);
            else if (type == MP_PKT_PICKUP_REQ) MpHandlePickupReqAtHost(m, peer, buf, (int)n, inv);
            else if (type == MP_PKT_THROW) MpHandleThrowAtHost(m, peer, buf, (int)n, inv);
        }
        else
        {
            if (type == MP_PKT_WELCOME) MpHandleWelcome(m, peer, buf, (int)n, now);
            else if (type == MP_PKT_SNAPSHOT) MpHandleSnapshot(m, peer, buf, (int)n, now);
            else if (type == MP_PKT_SHOT) MpHandleShotAtClient(m, peer, buf, (int)n);
            else if (type == MP_PKT_HIT) MpHandleHitAtClient(m, peer, buf, (int)n, player, stats, now);
            else if (type == MP_PKT_DEATH) MpHandleDeathAtClient(m, peer, buf, (int)n);
            else if (type == MP_PKT_DROPS) MpHandleDrops(m, peer, buf, (int)n, inv, now);
            else if (type == MP_PKT_PICKUP_GRANT) MpHandlePickupGrantAtClient(m, peer, buf, (int)n, inv);
        }
        if (m->mode == MP_OFFLINE) return;   // могли выйти из сети в обработчике
    }

    if (m->mode == MP_HOST)
    {
        MpPlayer *self = &m->players[m->myId];
        MpMakeSelfState(m, inv, stats, player->feet, localYaw, self);
        self->active = true;
        self->render = self->pos;

        for (int id = 2; id < MP_MAX_PLAYERS; id++)
        {
            MpPlayer *p = &m->players[id];
            if (p->active && now - p->lastSeen > MP_PLAYER_TIMEOUT)
            {
                p->active = false;
                m->peerOf[id] = 0;
                MpSetStatus(m, false, "Игрок отключился (%d в игре)", MpPlayerCount(m));
            }
        }

        m->snapshotTimer -= dt;
        if (m->snapshotTimer <= 0.0f)
        {
            m->snapshotTimer = MP_SNAP_INTERVAL;
            MpSendSnapshot(m);
            MpSendDrops(m, inv);
        }
    }
    else if (m->mode == MP_CLIENT)
    {
        if (!m->connected)
        {
            m->helloTimer -= dt;
            if (m->helloTimer <= 0.0f) { m->helloTimer = MP_HELLO_INTERVAL; MpSendHello(m); }
            float limit = m->link == MP_LINK_ROOM ? MP_JOIN_TIMEOUT_ROOM : MP_JOIN_TIMEOUT;
            if (now - m->connectStart > limit)
            {
                char target[96];
                snprintf(target, sizeof target, "%s", m->joinTarget);
                MpShutdown(m);
                MpSetStatus(m, true, "Не удалось подключиться к %s", target);
                return;
            }
        }
        else
        {
            m->stateTimer -= dt;
            if (m->stateTimer <= 0.0f)
            {
                m->stateTimer = MP_STATE_INTERVAL;
                MpPlayer self;
                MpMakeSelfState(m, inv, stats, player->feet, localYaw, &self);
                MpSendState(m, &self);
            }
            MpClientPickups(m, inv, player, dt);
            if (now - m->lastHostPacket > MP_HOST_TIMEOUT)
            {
                MpShutdown(m);
                MpSetStatus(m, true, "Связь с хостом потеряна");
                return;
            }
        }
    }

    // сглаживание позиций остальных игроков
    float k = 1.0f - expf(-dt*15.0f);
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
    {
        if (id == m->myId) continue;
        MpPlayer *p = &m->players[id];
        if (!p->active) continue;
        p->render.x += (p->pos.x - p->render.x)*k;
        p->render.y += (p->pos.y - p->render.y)*k;
        p->render.z += (p->pos.z - p->render.z)*k;
    }
}

// ---------------------------------------------------------------- отрисовка 3D

// Рисовать внутри BeginMode3D, под BeginShaderMode(inv.cutout) (чтобы прозрачный фон png не рисовался).
// Биллборд поворачивается вокруг оси Y, так что персонаж всегда стоит вертикально.
// Если игрок держит предмет — он рисуется в руке (дробовик — крупно, перед игроком).
static void DrawNetPlayers(const Multiplayer *m, Camera3D view, const Inventory *inv, Texture2D playerTex)
{
    if (m->mode == MP_OFFLINE || playerTex.id == 0) return;
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
    {
        if (id == m->myId) continue;
        const MpPlayer *p = &m->players[id];
        if (!p->active) continue;
        Vector3 feet = p->render;
        Vector3 center = { feet.x, feet.y + MP_BILLBOARD_HEIGHT*0.5f, feet.z };
        if (p->down) continue;
        DrawBillboard(view, playerTex, center, MP_BILLBOARD_HEIGHT, Color{ 235, 230, 255, 255 });
        if (!inv || p->held == 0 || p->held >= ITEM_COUNT) continue;
        Texture2D heldTex = inv->tex[p->held];
        if (heldTex.id == 0) continue;

        // направление от игрока к камере и «правая рука» на экране
        float dirX = view.position.x - center.x, dirZ = view.position.z - center.z;
        float len = sqrtf(dirX*dirX + dirZ*dirZ);
        if (len < 0.001f) { dirX = 1.0f; dirZ = 0.0f; len = 1.0f; }
        dirX /= len; dirZ /= len;
        float rightX = dirZ, rightZ = -dirX;

        bool shotgun = p->held == ITEM_SHOTGUN;
        float size = shotgun ? 1.25f : ItemDefaults(p->held).size*0.95f;
        if (size < 0.25f) size = 0.25f;
        float toward = shotgun ? 0.42f : 0.30f;
        float side = shotgun ? 0.26f : 0.42f;
        Vector3 hand = {
            center.x + dirX*toward + rightX*side,
            feet.y + (shotgun ? 1.02f : 1.0f),
            center.z + dirZ*toward + rightZ*side
        };
        DrawBillboard(view, heldTex, hand, size, Color{ 222, 216, 250, 255 });
    }
}

// Дробь, трассеры и маркеры попаданий чужих выстрелов. Рисовать в BeginMode3D без шейдера.
static void DrawNetShots(const Multiplayer *m)
{
    for (int i = 0; i < MP_MAX_SHOTS; i++)
    {
        const MpShotFx *fx = &m->shots[i];
        if (!fx->active) continue;
        float age = fx->age;
        Vector3 from = Vector3Add(fx->origin, Vector3Add(Vector3Scale(fx->look, 0.5f), Vector3{ 0.0f, -0.12f, 0.0f }));

        if (age < 0.07f)
            DrawSphere(from, 0.14f, Color{ 255, 240, 180, 255 });

        for (int p = 0; p < fx->count && p < SG_PELLETS; p++)
        {
            Vector3 end = fx->end[p];
            Vector3 delta = Vector3Subtract(end, from);
            float len = Vector3Length(delta);

            if (age < MP_SHOT_TRACER)
            {
                float k = 1.0f - age/MP_SHOT_TRACER;
                DrawLine3D(from, end, Color{ 255, 230, (unsigned char)(110 + 110*k), 255 });
            }
            if (age < MP_SHOT_FLY && len > 0.01f)
            {
                float t = age/MP_SHOT_FLY;
                t = 1.0f - (1.0f - t)*(1.0f - t);
                Vector3 pos = Vector3Add(from, Vector3Scale(delta, t));
                DrawSphere(pos, 0.035f, Color{ 255, 250, 200, 255 });
            }
            if (fx->hit[p] && age < MP_SHOT_LIFE)
            {
                float k = 1.0f - age/MP_SHOT_LIFE;
                float size = 0.06f + 0.04f*(1.0f - k);
                Color c = { 255, (unsigned char)(110 + 110*k), 20, 255 };
                DrawCube(end, size, size, size, c);
            }
        }
    }
}

// ---------------------------------------------------------------- интерфейс

static void MpText(Font font, const char *text, float x, float y, float size, Color color)
{
    DrawTextEx(font, text, Vector2{ x + 2.0f, y + 2.0f }, size, 1, Fade(BLACK, 0.75f));
    DrawTextEx(font, text, Vector2{ x, y }, size, 1, color);
}

static void MpTextCentered(Font font, const char *text, float cx, float y, float size, Color color)
{
    float w = MeasureTextEx(font, text, size, 1).x;
    MpText(font, text, cx - w*0.5f, y, size, color);
}

// Имена и полоски здоровья над другими игроками (экранные координаты).
static void DrawNetPlayerTags(const Multiplayer *m, Camera3D view, Font font)
{
    if (m->mode == MP_OFFLINE) return;
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float ui = MpUiScale(), fs = 16.0f*ui;
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
    {
        if (id == m->myId) continue;
        const MpPlayer *p = &m->players[id];
        if (!p->active) continue;
        Vector3 head = { p->render.x, p->render.y + (p->down ? 0.8f : BODY_HEIGHT) + 0.38f, p->render.z };
        Vector3 fwd = Vector3Normalize(Vector3Subtract(view.target, view.position));
        if (Vector3DotProduct(Vector3Subtract(head, view.position), fwd) <= 0.1f) continue;   // за камерой
        Vector2 s = GetWorldToScreen(head, view);
        if (s.x < -120 || s.x > sw + 120 || s.y < -60 || s.y > sh + 60) continue;

        char label[64];
        int hp = (int)fmaxf(0.0f, p->hp + 0.5f);
        int maxHp = (int)fmaxf(1.0f, p->maxHp);
        snprintf(label, sizeof label, "Игрок %d  %d/%d", id, hp, maxHp);
        float tw = MeasureTextEx(font, label, fs, 1).x;
        float bw = 84.0f*ui, bh = 6.0f*ui;
        float x = s.x - bw*0.5f, y = s.y;
        MpText(font, label, s.x - tw*0.5f, y - fs - 4.0f*ui, fs, Color{ 235, 230, 255, 255 });
        DrawRectangle((int)x, (int)y, (int)bw, (int)bh, Fade(BLACK, 0.65f));
        float frac = Clamp(p->hp/p->maxHp, 0.0f, 1.0f);
        Color hpc = frac > 0.5f ? Color{ 120, 235, 120, 255 } :
                    (frac > 0.25f ? Color{ 255, 205, 80, 255 } : Color{ 255, 90, 90, 255 });
        DrawRectangle((int)x, (int)y, (int)(bw*frac), (int)bh, hpc);
    }
}

// HUD поверх игры (экранные координаты)
static void DrawMultiplayerHud(const Multiplayer *m, Font font)
{
    float ui = MpUiScale();
    float size = 20.0f*ui;

    if (m->hurtFlash > 0.0f)
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                      Fade(Color{ 255, 30, 30, 255 }, fminf(m->hurtFlash, 0.8f)*0.5f));

    if (m->killMsgTime > 0.0f && m->killMsg[0])
        MpTextCentered(font, m->killMsg, GetScreenWidth()*0.5f, 84.0f*ui, 28.0f*ui, Color{ 255, 120, 120, 255 });

    if (m->mode == MP_OFFLINE)
    {
        const char *hint = "F12 !connect — сеть";
        float w = MeasureTextEx(font, hint, size*0.9f, 1).x;
        MpText(font, hint, GetScreenWidth() - w - 24.0f*ui, 18.0f*ui, size*0.9f, Fade(RAYWHITE, 0.55f));
        return;
    }

    char line[160];
    float x = 24.0f*ui, y = 16.0f*ui;
    Color accent = { 190, 170, 255, 255 };
    if (m->mode == MP_HOST)
    {
        snprintf(line, sizeof line, "Хост • игроков: %d", MpPlayerCount(m));
        MpText(font, line, x, y, size, accent); y += size + 6.0f*ui;
        if (m->link == MP_LINK_ROOM)
        {
            if (m->roomCode[0]) snprintf(line, sizeof line, "Код комнаты: %s", m->roomCode);
            else snprintf(line, sizeof line, "Получение кода комнаты...");
            MpText(font, line, x, y, size, m->roomCode[0] ? YELLOW : Fade(RAYWHITE, 0.7f));
        }
        else snprintf(line, sizeof line, "UDP порт %d", MP_DEFAULT_PORT), MpText(font, line, x, y, size, Fade(RAYWHITE, 0.8f));
    }
    else if (m->connected)
    {
        snprintf(line, sizeof line, "В сети • игроков: %d", MpPlayerCount(m));
        MpText(font, line, x, y, size, accent);
    }
    else
    {
        snprintf(line, sizeof line, "Подключение...");
        MpText(font, line, x, y, size, YELLOW);
    }
}

// Компактная панель меню: при масштабе 2x (4K) это 1160x652 пикселя и
// целиком помещается в окно 1280x720, поэтому размер меню одинаков в окне и в полном экране.
#define MP_MENU_W    580.0f
#define MP_MENU_H    326.0f
#define MP_MENU_PAD   28.0f

// Масштаб меню = UiScale (от монитора). Страховка: если панель всё же не влезает
// в окно (5K/8K монитор в маленьком окне), она пропорционально уменьшается.
static float MpMenuUi(void)
{
    float ui = MpUiScale();
    float fit = fminf((GetScreenWidth() - 16.0f)/MP_MENU_W,
                      (GetScreenHeight() - 16.0f)/MP_MENU_H);
    if (fit < ui) ui = fit;
    return ui;
}

typedef struct MpLayout {
    Rectangle panel;
    Rectangle input;
    Rectangle buttons[4];
    int count;
} MpLayout;

static void MpMakeLayout(const Multiplayer *m, MpLayout *l)
{
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float ui = MpMenuUi();
    float w = MP_MENU_W*ui, h = MP_MENU_H*ui;
    l->panel = Rectangle{ (sw - w)*0.5f, (sh - h)*0.5f, w, h };
    float bx = l->panel.x + MP_MENU_PAD*ui, bw = w - 2.0f*MP_MENU_PAD*ui;
    float py = l->panel.y;
    l->count = 0;
    l->input = Rectangle{ 0, 0, 0, 0 };
    if (m->mode == MP_OFFLINE)
    {
        l->buttons[l->count++] = Rectangle{ bx, py + 104.0f*ui, bw, 30.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 138.0f*ui, bw, 30.0f*ui };
        l->input = Rectangle{ bx, py + 192.0f*ui, bw, 30.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 228.0f*ui, bw, 30.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 262.0f*ui, bw, 30.0f*ui };
    }
    else
    {
        l->buttons[l->count++] = Rectangle{ bx, py + 208.0f*ui, bw, 32.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 246.0f*ui, bw, 32.0f*ui };
    }
}

static const char *MpButtonLabel(const Multiplayer *m, int index)
{
    if (m->mode == MP_OFFLINE)
    {
        if (index == 0) return "Создать игру (UDP, порт 7777)";
        if (index == 1) return "Создать комнату (код, через интернет)";
        if (index == 2) return "Подключиться";
        if (index == 3) return "Закрыть";
    }
    else
    {
        if (index == 0) return m->mode == MP_HOST ? "Остановить игру" :
                              (m->connected ? "Отключиться" : "Отмена");
        if (index == 1) return "Закрыть";
    }
    return "";
}

static void MpCloseMenu(Multiplayer *m)
{
    m->menuOpen = false;
    DisableCursor();
}

// Ввод в меню (F2 и клики/текст). allowToggle — можно ли сейчас открыть/закрыть меню.
static void UpdateMultiplayerUI(Multiplayer *m, bool allowToggle)
{
    if (allowToggle && IsKeyPressed(KEY_F2))
    {
        m->menuOpen = !m->menuOpen;
        if (m->menuOpen) EnableCursor();
        else DisableCursor();
    }
    if (!m->menuOpen) return;

    if (m->mode == MP_OFFLINE)
    {
        int len = (int)strlen(m->input);
        int maxLen = (int)sizeof(m->input) - 1;
        int ch;
        while ((ch = GetCharPressed()) != 0)
            if (ch >= 32 && ch < 127 && len < maxLen) { m->input[len++] = (char)ch; m->input[len] = '\0'; }
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_V))
        {
            const char *clip = GetClipboardText();
            for (; clip && *clip && len < maxLen; clip++)
                if (*clip >= 32 && *clip < 127) { m->input[len++] = *clip; m->input[len] = '\0'; }
        }
        if (IsKeyPressed(KEY_BACKSPACE) && len > 0) m->input[--len] = '\0';
    }

    MpLayout l;
    MpMakeLayout(m, &l);
    int action = -1;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        Vector2 mouse = GetMousePosition();
        for (int i = 0; i < l.count; i++)
            if (CheckCollisionPointRec(mouse, l.buttons[i])) action = i;
    }
    bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);

    if (m->mode == MP_OFFLINE)
    {
        if (action == 0) MpHost(m, false, MP_DEFAULT_PORT);
        else if (action == 1) MpHost(m, true, 0);
        else if (action == 2 || (enter && m->input[0])) MpJoin(m, m->input);
        else if (action == 3) MpCloseMenu(m);
    }
    else
    {
        if (action == 0)
        {
            if (m->mode == MP_HOST) MpStop(m, "Игра остановлена");
            else if (m->connected) MpStop(m, "Вы отключились");
            else MpStop(m, "Подключение отменено");
        }
        else if (action == 1) MpCloseMenu(m);
    }
}

static void DrawMpButton(Font font, Rectangle r, const char *label, float ui)
{
    Vector2 mouse = GetMousePosition();
    bool hover = CheckCollisionPointRec(mouse, r);
    float fs = 17.5f*ui;
    if (hover)
    {
        DrawRectangleRec(r, Color{ 70, 56, 110, 255 });
        DrawRectangleLinesEx(r, 2.0f*ui, YELLOW);
    }
    else
    {
        DrawRectangleRec(r, Color{ 42, 36, 64, 255 });
        DrawRectangleLinesEx(r, 1.0f*ui, Color{ 130, 110, 180, 255 });
    }
    Vector2 size = MeasureTextEx(font, label, fs, 1);
    MpText(font, label, r.x + (r.width - size.x)*0.5f, r.y + (r.height - size.y)*0.5f, fs, RAYWHITE);
}

static void DrawMultiplayerMenu(const Multiplayer *m, Font font)
{
    if (!m->menuOpen) return;
    float ui = MpMenuUi();
    MpLayout l;
    MpMakeLayout(m, &l);
    Rectangle p = l.panel;

    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(BLACK, 0.55f));
    DrawRectangleRec(p, Color{ 22, 18, 34, 248 });
    DrawRectangleLinesEx(p, 2.0f*ui, VIOLET);

    float left = p.x + MP_MENU_PAD*ui;
    MpText(font, "МУЛЬТИПЛЕЕР", left, p.y + 10.0f*ui, 24.0f*ui, YELLOW);

    const char *status = m->status[0] ? m->status : "";
    static char wrap[2][128];
    wrap[0][0] = wrap[1][0] = '\0';
    int sAt = 0, wAt = 0;
    int maxChars = 84;
    for (const char *c = status; *c && sAt < 2; c++)
    {
        if (wAt >= maxChars && *c == ' ') { wrap[sAt][wAt] = '\0'; sAt++; wAt = 0; continue; }
        if (wAt < 127) { wrap[sAt][wAt++] = *c; wrap[sAt][wAt] = '\0'; }
    }
    Color statusColor = m->statusError ? Color{ 255, 110, 110, 255 } : Color{ 200, 200, 225, 255 };
    if (wrap[0][0]) MpText(font, wrap[0], left, p.y + 42.0f*ui, 14.5f*ui, statusColor);
    if (wrap[1][0]) MpText(font, wrap[1], left, p.y + 60.0f*ui, 14.5f*ui, statusColor);

    if (m->mode == MP_OFFLINE)
    {
        MpText(font, "Создать игру для друзей:", left, p.y + 88.0f*ui, 13.5f*ui, Fade(RAYWHITE, 0.65f));
        MpText(font, "Адрес (IP:порт) или код комнаты:", left, p.y + 175.0f*ui, 13.5f*ui, Fade(RAYWHITE, 0.65f));

        DrawRectangleRec(l.input, Color{ 12, 10, 20, 255 });
        DrawRectangleLinesEx(l.input, 1.5f*ui, VIOLET);
        float fs = 17.0f*ui;
        float th = MeasureTextEx(font, "Ag", fs, 1).y;
        float ty = l.input.y + (l.input.height - th)*0.5f;
        if (m->input[0]) MpText(font, m->input, l.input.x + 10.0f*ui, ty, fs, RAYWHITE);
        else MpText(font, "127.0.0.1:7777  или  ABCDEF", l.input.x + 10.0f*ui, ty, fs, Fade(RAYWHITE, 0.35f));
        if (m->input[0] && fmodf((float)GetTime(), 1.0f) < 0.5f)
        {
            float tw = MeasureTextEx(font, m->input, fs, 1).x;
            DrawRectangle((int)(l.input.x + 12.0f*ui + tw), (int)(l.input.y + 6.0f*ui),
                          (int)(2.0f*ui), (int)(l.input.height - 12.0f*ui), RAYWHITE);
        }

        for (int i = 0; i < l.count; i++) DrawMpButton(font, l.buttons[i], MpButtonLabel(m, i), ui);

        MpText(font, "IP:порт — UDP 7777 • 6 символов — комната • закрыть меню",
               left, p.y + 306.0f*ui, 12.5f*ui, Fade(RAYWHITE, 0.55f));
    }
    else
    {
        char info[160];
        if (m->mode == MP_HOST)
        {
            snprintf(info, sizeof info, "Вы хост • игроков в игре: %d", MpPlayerCount(m));
            MpText(font, info, left, p.y + 92.0f*ui, 19.0f*ui, RAYWHITE);
            if (m->link == MP_LINK_ROOM)
            {
                if (m->roomCode[0])
                {
                    MpText(font, "Код комнаты (передайте друзьям):", left, p.y + 124.0f*ui, 14.0f*ui, Fade(RAYWHITE, 0.65f));
                    MpTextCentered(font, m->roomCode, p.x + p.width*0.5f, p.y + 146.0f*ui, 34.0f*ui, YELLOW);
                }
                else
                {
                    MpText(font, "Получаем код комнаты у relay...", left, p.y + 140.0f*ui, 17.0f*ui, YELLOW);
                }
            }
            else
            {
                MpText(font, "Друзья подключаются по вашему IP и порту 7777.", left, p.y + 126.0f*ui, 15.5f*ui, Fade(RAYWHITE, 0.8f));
                MpText(font, "Пример: 192.168.1.10:7777", left, p.y + 148.0f*ui, 15.5f*ui, Fade(RAYWHITE, 0.8f));
            }
        }
        else if (m->connected)
        {
            snprintf(info, sizeof info, "Вы подключены • игроков в игре: %d", MpPlayerCount(m));
            MpText(font, info, left, p.y + 92.0f*ui, 19.0f*ui, RAYWHITE);
            MpText(font, "Остальные игроки видны как фигуры с player.png;", left, p.y + 126.0f*ui, 14.0f*ui, Fade(RAYWHITE, 0.7f));
            MpText(font, "предметы, выстрелы и урон синхронизируются.", left, p.y + 146.0f*ui, 14.0f*ui, Fade(RAYWHITE, 0.7f));
        }
        else
        {
            snprintf(info, sizeof info, "Подключение к %s ...", m->joinTarget);
            MpText(font, info, left, p.y + 92.0f*ui, 19.0f*ui, YELLOW);
            if (m->link == MP_LINK_ROOM)
                MpText(font, "Комната через relay: соединение может занять 10–20 секунд.", left, p.y + 130.0f*ui, 14.0f*ui, Fade(RAYWHITE, 0.7f));
        }
        for (int i = 0; i < l.count; i++) DrawMpButton(font, l.buttons[i], MpButtonLabel(m, i), ui);
        MpText(font, "закрыть меню. Игра при этом не ставится на паузу.",
               left, p.y + 306.0f*ui, 12.5f*ui, Fade(RAYWHITE, 0.55f));
    }
}

#endif
