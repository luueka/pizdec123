#ifndef MULTIPLAYER_H
#define MULTIPLAYER_H

// Базовый мультиплеер поверх сетевого слоя purr (см. purr_bridge.c).
// Хост авторитетно хранит позиции всех игроков и рассылает снапшоты 20 раз в секунду,
// клиенты отправляют хосту свою позицию/поворот. Остальные игроки рисуются
// биллбордами с текстурой player.png.
//
// Управление: F2 — меню сети. В нём можно создать UDP-игру (порт 7777),
// создать комнату с кодом (через relay PurrLay) или подключиться по адресу/коду.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "raylib.h"
#include "raymath.h"
#include "player.h"
#include "purr_bridge.h"

#define MP_MAX_PLAYERS     16
#define MP_DEFAULT_PORT    7777
#define MP_PROTOCOL        1
#define MP_MAGIC           0x4D503334u   // "MP34"
#define MP_STATE_INTERVAL  0.05f         // 20 Гц: позиция клиента -> хост
#define MP_SNAP_INTERVAL   0.05f         // 20 Гц: снапшот мира -> клиенты
#define MP_HELLO_INTERVAL  0.20f
#define MP_PLAYER_TIMEOUT  5.0f          // хост забывает молчащего клиента
#define MP_HOST_TIMEOUT    6.0f          // клиент считает, что связь с хостом потеряна
#define MP_JOIN_TIMEOUT    10.0f         // UDP: ждём ответ хоста
#define MP_JOIN_TIMEOUT_ROOM 30.0f       // комната: relay + P2P рукопожатие идут дольше
#define MP_PACKET_MAX      1200
#define MP_BILLBOARD_HEIGHT 1.8f

enum MpMode { MP_OFFLINE = 0, MP_HOST, MP_CLIENT };
enum MpLink { MP_LINK_NONE = 0, MP_LINK_UDP, MP_LINK_ROOM };
enum MpPacket { MP_PKT_HELLO = 1, MP_PKT_WELCOME = 2, MP_PKT_STATE = 3, MP_PKT_SNAPSHOT = 4 };

struct MpPlayer {
    bool active;
    Vector3 pos;        // последняя известная позиция ног
    Vector3 render;     // сглаженная позиция для отрисовки
    float yaw;
    float lastSeen;     // GetTime() последнего обновления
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
};

// ---------------------------------------------------------------- упаковка

static void MpPutU8(uint8_t *b, int *at, uint8_t v) { b[(*at)++] = v; }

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
    if (type < MP_PKT_HELLO || type > MP_PKT_SNAPSHOT) return 0;
    return type;
}

static Vector3 MpClampPos(float x, float y, float z)
{
    if (!isfinite(x)) x = 0.0f;
    if (!isfinite(y)) y = 0.0f;
    if (!isfinite(z)) z = 0.0f;
    return Vector3{ Clamp(x, -MAP_HALF, MAP_HALF), Clamp(y, -10.0f, 100.0f), Clamp(z, -MAP_HALF, MAP_HALF) };
}

// ---------------------------------------------------------------- служебное

static float MpUiScale(void) { return GetScreenHeight()/720.0f; }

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
        // убираем пробелы из кода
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
        // joinTarget для комнаты — сам код, без пробелов
        char code[16]; int n = 0;
        for (const char *c = text; *c && n < 15; c++) if (*c != ' ') code[n++] = *c;
        code[n] = '\0';
        snprintf(m->joinTarget, sizeof m->joinTarget, "%s", code);
    }
}

// ---------------------------------------------------------------- пакеты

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

static void MpSendState(const Multiplayer *m, Vector3 feet, float yaw)
{
    uint8_t buf[32];
    int at = MpHeader(buf, MP_PKT_STATE);
    MpPutU8(buf, &at, m->myId);
    MpPutF32(buf, &at, feet.x);
    MpPutF32(buf, &at, feet.y);
    MpPutF32(buf, &at, feet.z);
    MpPutF32(buf, &at, yaw);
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
        MpPutU8(buf, &at, (uint8_t)id);
        MpPutF32(buf, &at, p->pos.x);
        MpPutF32(buf, &at, p->pos.y);
        MpPutF32(buf, &at, p->pos.z);
        MpPutF32(buf, &at, p->yaw);
        count++;
    }
    buf[countAt] = (uint8_t)count;
    for (int id = 2; id < MP_MAX_PLAYERS; id++)
        if (m->players[id].active && m->peerOf[id])
            purr_mp_send(m->peerOf[id], buf, (uint32_t)at);
}

static void MpHandleHello(Multiplayer *m, uint32_t peer, float now)
{
    // уже знакомый peer — просто повторяем WELCOME (мог потеряться)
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
        p->active = true;
        p->pos = spawn;
        p->render = spawn;
        p->yaw = 0.0f;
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
    float x = 0, y = 0, z = 0, yaw = 0;
    if (!MpGetU8(buf, size, &at, &id) || !MpGetF32(buf, size, &at, &x) || !MpGetF32(buf, size, &at, &y) ||
        !MpGetF32(buf, size, &at, &z) || !MpGetF32(buf, size, &at, &yaw)) return;
    if (id < 2 || id >= MP_MAX_PLAYERS) return;
    MpPlayer *p = &m->players[id];
    if (!p->active || m->peerOf[id] != peer) return;
    p->pos = MpClampPos(x, y, z);
    p->yaw = isfinite(yaw) ? yaw : 0.0f;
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
        float x = 0, y = 0, z = 0, yaw = 0;
        if (!MpGetU8(buf, size, &at, &id) || !MpGetF32(buf, size, &at, &x) || !MpGetF32(buf, size, &at, &y) ||
            !MpGetF32(buf, size, &at, &z) || !MpGetF32(buf, size, &at, &yaw)) return;   // битый пакет — отбрасываем
        if (id == 0 || id >= MP_MAX_PLAYERS) continue;
        if (id == m->myId) continue;
        seen[id] = true;
        MpPlayer *p = &m->players[id];
        Vector3 pos = MpClampPos(x, y, z);
        if (!p->active) { p->active = true; p->render = pos; }
        p->pos = pos;
        p->yaw = isfinite(yaw) ? yaw : 0.0f;
        p->lastSeen = now;
    }
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
        if (id != m->myId && m->players[id].active && !seen[id]) m->players[id].active = false;
    m->lastHostPacket = now;
}

// ---------------------------------------------------------------- обновление сети

// Вызывать каждый кадр в игре (не в редакторе). localFeet/localYaw — состояние этого игрока.
static void UpdateMultiplayer(Multiplayer *m, Vector3 localFeet, float localYaw)
{
    float now = (float)GetTime();
    float dt = fminf(GetFrameTime(), 0.05f);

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
    uint8_t buf[2048];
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
        }
        else
        {
            if (type == MP_PKT_WELCOME) MpHandleWelcome(m, peer, buf, (int)n, now);
            else if (type == MP_PKT_SNAPSHOT) MpHandleSnapshot(m, peer, buf, (int)n, now);
        }
        if (m->mode == MP_OFFLINE) return;   // могли выйти из сети в обработчике
    }

    if (m->mode == MP_HOST)
    {
        MpPlayer *self = &m->players[m->myId];
        self->active = true;
        self->pos = localFeet;
        self->render = localFeet;
        self->yaw = localYaw;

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
            if (m->stateTimer <= 0.0f) { m->stateTimer = MP_STATE_INTERVAL; MpSendState(m, localFeet, localYaw); }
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
static void DrawNetPlayers(const Multiplayer *m, Camera3D view, Texture2D playerTex)
{
    if (m->mode == MP_OFFLINE || playerTex.id == 0) return;
    for (int id = 1; id < MP_MAX_PLAYERS; id++)
    {
        if (id == m->myId) continue;
        const MpPlayer *p = &m->players[id];
        if (!p->active) continue;
        Vector3 center = { p->render.x, p->render.y + MP_BILLBOARD_HEIGHT*0.5f, p->render.z };
        DrawBillboard(view, playerTex, center, MP_BILLBOARD_HEIGHT, Color{ 235, 230, 255, 255 });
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

// HUD поверх игры (экранные координаты)
static void DrawMultiplayerHud(const Multiplayer *m, Font font)
{
    float ui = MpUiScale();
    float size = 20.0f*ui;

    if (m->mode == MP_OFFLINE)
    {
        const char *hint = "F2 — сеть";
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

typedef struct MpLayout {
    Rectangle panel;
    Rectangle input;
    Rectangle buttons[4];
    int count;
} MpLayout;

static void MpMakeLayout(const Multiplayer *m, MpLayout *l)
{
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float ui = MpUiScale();
    float w = 760.0f*ui, h = 560.0f*ui;
    l->panel = Rectangle{ (sw - w)*0.5f, (sh - h)*0.5f, w, h };
    float bx = l->panel.x + 40.0f*ui, bw = w - 80.0f*ui;
    float py = l->panel.y;
    l->count = 0;
    l->input = Rectangle{ 0, 0, 0, 0 };
    if (m->mode == MP_OFFLINE)
    {
        l->buttons[l->count++] = Rectangle{ bx, py + 160.0f*ui, bw, 48.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 220.0f*ui, bw, 48.0f*ui };
        l->input = Rectangle{ bx, py + 318.0f*ui, bw, 46.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 376.0f*ui, bw, 48.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 444.0f*ui, bw, 44.0f*ui };
    }
    else
    {
        l->buttons[l->count++] = Rectangle{ bx, py + 300.0f*ui, bw, 48.0f*ui };
        l->buttons[l->count++] = Rectangle{ bx, py + 362.0f*ui, bw, 48.0f*ui };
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
    float fs = 22.0f*ui;
    if (hover)
    {
        DrawRectangleRec(r, Color{ 70, 56, 110, 255 });
        DrawRectangleLinesEx(r, 2.0f, YELLOW);
    }
    else
    {
        DrawRectangleRec(r, Color{ 42, 36, 64, 255 });
        DrawRectangleLinesEx(r, 1.0f, Color{ 130, 110, 180, 255 });
    }
    Vector2 size = MeasureTextEx(font, label, fs, 1);
    MpText(font, label, r.x + (r.width - size.x)*0.5f, r.y + (r.height - size.y)*0.5f, fs, RAYWHITE);
}

static void DrawMultiplayerMenu(const Multiplayer *m, Font font)
{
    if (!m->menuOpen) return;
    float ui = MpUiScale();
    MpLayout l;
    MpMakeLayout(m, &l);
    Rectangle p = l.panel;

    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(BLACK, 0.55f));
    DrawRectangleRec(p, Color{ 22, 18, 34, 248 });
    DrawRectangleLinesEx(p, 2.0f, VIOLET);

    float left = p.x + 40.0f*ui;
    MpText(font, "МУЛЬТИПЛЕЕР", left, p.y + 22.0f*ui, 34.0f*ui, YELLOW);

    // строка статуса / подсказка
    const char *status = m->status[0] ? m->status : "";
    static char wrap[2][128];
    wrap[0][0] = wrap[1][0] = '\0';
    int sAt = 0, wAt = 0;
    int maxChars = 66;
    for (const char *c = status; *c && sAt < 2; c++)
    {
        if (wAt >= maxChars && *c == ' ') { wrap[sAt][wAt] = '\0'; sAt++; wAt = 0; continue; }
        if (wAt < 127) { wrap[sAt][wAt++] = *c; wrap[sAt][wAt] = '\0'; }
    }
    Color statusColor = m->statusError ? Color{ 255, 110, 110, 255 } : Color{ 200, 200, 225, 255 };
    if (wrap[0][0]) MpText(font, wrap[0], left, p.y + 76.0f*ui, 19.0f*ui, statusColor);
    if (wrap[1][0]) MpText(font, wrap[1], left, p.y + 102.0f*ui, 19.0f*ui, statusColor);

    if (m->mode == MP_OFFLINE)
    {
        // подписи над кнопками
        MpText(font, "Создать игру для друзей:", left, p.y + 138.0f*ui, 17.0f*ui, Fade(RAYWHITE, 0.65f));
        MpText(font, "Адрес (IP:порт) или код комнаты:", left, p.y + 294.0f*ui, 17.0f*ui, Fade(RAYWHITE, 0.65f));

        // поле ввода
        DrawRectangleRec(l.input, Color{ 12, 10, 20, 255 });
        DrawRectangleLinesEx(l.input, 1.5f, VIOLET);
        float fs = 22.0f*ui;
        float ty = l.input.y + (l.input.height - fs)*0.5f;
        if (m->input[0]) MpText(font, m->input, l.input.x + 12.0f*ui, ty, fs, RAYWHITE);
        else MpText(font, "127.0.0.1:7777  или  ABCDEF", l.input.x + 12.0f*ui, ty, fs, Fade(RAYWHITE, 0.35f));
        if (m->input[0] && fmodf((float)GetTime(), 1.0f) < 0.5f)
        {
            float tw = MeasureTextEx(font, m->input, fs, 1).x;
            DrawRectangle((int)(l.input.x + 14.0f*ui + tw), (int)(l.input.y + 9.0f*ui), 2, (int)(l.input.height - 18.0f*ui), RAYWHITE);
        }

        for (int i = 0; i < l.count; i++) DrawMpButton(font, l.buttons[i], MpButtonLabel(m, i), ui);

        MpText(font, "IP:порт — прямой UDP (порт 7777 по умолчанию). 6 символов — комната через интернет.",
               left, p.y + 502.0f*ui, 15.5f*ui, Fade(RAYWHITE, 0.55f));
        MpText(font, "F2 — закрыть меню. Игра при этом не ставится на паузу.",
               left, p.y + 524.0f*ui, 15.5f*ui, Fade(RAYWHITE, 0.55f));
    }
    else
    {
        char info[160];
        if (m->mode == MP_HOST)
        {
            snprintf(info, sizeof info, "Вы хост • игроков в игре: %d", MpPlayerCount(m));
            MpText(font, info, left, p.y + 142.0f*ui, 24.0f*ui, RAYWHITE);
            if (m->link == MP_LINK_ROOM)
            {
                if (m->roomCode[0])
                {
                    MpText(font, "Код комнаты (передайте друзьям):", left, p.y + 186.0f*ui, 18.0f*ui, Fade(RAYWHITE, 0.65f));
                    MpTextCentered(font, m->roomCode, p.x + p.width*0.5f, p.y + 212.0f*ui, 46.0f*ui, YELLOW);
                }
                else
                {
                    MpText(font, "Получаем код комнаты у relay...", left, p.y + 196.0f*ui, 22.0f*ui, YELLOW);
                }
            }
            else
            {
                MpText(font, "Друзья подключаются по вашему IP и порту 7777.", left, p.y + 190.0f*ui, 20.0f*ui, Fade(RAYWHITE, 0.8f));
                MpText(font, "Пример: 192.168.1.10:7777", left, p.y + 220.0f*ui, 20.0f*ui, Fade(RAYWHITE, 0.8f));
            }
        }
        else if (m->connected)
        {
            snprintf(info, sizeof info, "Вы подключены • игроков в игре: %d", MpPlayerCount(m));
            MpText(font, info, left, p.y + 160.0f*ui, 24.0f*ui, RAYWHITE);
            MpText(font, "Остальные игроки видны как фигуры с player.png.", left, p.y + 204.0f*ui, 19.0f*ui, Fade(RAYWHITE, 0.7f));
        }
        else
        {
            snprintf(info, sizeof info, "Подключение к %s ...", m->joinTarget);
            MpText(font, info, left, p.y + 160.0f*ui, 24.0f*ui, YELLOW);
            if (m->link == MP_LINK_ROOM)
                MpText(font, "Комната через relay: соединение может занять 10–20 секунд.", left, p.y + 204.0f*ui, 19.0f*ui, Fade(RAYWHITE, 0.7f));
        }
        for (int i = 0; i < l.count; i++) DrawMpButton(font, l.buttons[i], MpButtonLabel(m, i), ui);
        MpText(font, "F2 — закрыть меню. Игра при этом не ставится на паузу.",
               left, p.y + 524.0f*ui, 15.5f*ui, Fade(RAYWHITE, 0.55f));
    }
}

#endif
