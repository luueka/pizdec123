// Реализация моста к сетевому слою purr. Компилируется как C (gcc),
// потому что заголовки purr — чистый C (designated initializers, _Noreturn и т.п.).

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "purr/platform.h"
#include "purr/page.h"

// Символы, которые нужны объектникам платформенной библиотеки (rooms.c, io.c и др.),
// но обычно приходят из хост-программы purr. Даём простые реализации.
void *purr_alloc(size_t size) { return malloc(size); }
void *purr_alloc_zeroed(size_t count, size_t size) { return calloc(count, size); }
void *purr_realloc(void *p, size_t old_size, size_t size) { (void)old_size; return realloc(p, size); }
bool purr_hidden(void) { return false; }

#include "purr_bridge.h"

#define MP_MAX_PEERS 64
#define MP_NET_ADDRESS_BYTES 64

typedef struct {
    bool used;
    purr_address addr;
} MpPeer;

static purr_transport g_transport;
static bool g_open;
static bool g_room;
static purr_address g_server;
static MpPeer g_peers[MP_MAX_PEERS];

static void clear_peers(void) { memset(g_peers, 0, sizeof g_peers); }

static bool address_equal(purr_address a, purr_address b)
{
    return a.kind == b.kind && a.host == b.host && a.port == b.port;
}

static uint32_t peer_for(purr_address a)
{
    for (uint32_t i = 0; i < MP_MAX_PEERS; i++)
        if (g_peers[i].used && address_equal(g_peers[i].addr, a)) return i + 1u;
    for (uint32_t i = 0; i < MP_MAX_PEERS; i++)
        if (!g_peers[i].used)
        {
            g_peers[i].used = true;
            g_peers[i].addr = a;
            return i + 1u;
        }
    return 0;
}

static void reset_state(void)
{
    memset(&g_transport, 0, sizeof g_transport);
    memset(&g_server, 0, sizeof g_server);
    g_open = false;
    g_room = false;
    clear_peers();
}

int purr_mp_udp_host(uint16_t port)
{
    purr_mp_close();
    purr_transport t = {0};
    if (!purr_platform_udp_open(port, &t)) return 0;
    g_transport = t;
    g_open = true;
    g_room = false;
    return 1;
}

int purr_mp_udp_join(const char *address, uint16_t default_port)
{
    purr_mp_close();
    if (!address || !address[0]) return 0;

    purr_address server = {0};
    if (!purr_platform_resolve(address, default_port, &server) || server.kind != PURR_ADDRESS_IPV4) return 0;

    purr_transport t = {0};
    if (!purr_platform_udp_open(0, &t)) return 0;

    g_transport = t;
    g_server = server;
    g_open = true;
    g_room = false;
    clear_peers();
    return 1;
}

int purr_mp_room_host(void)
{
    purr_mp_close();
    purr_transport t = {0};
    if (!purr_platform_room_host(&t)) return 0;
    g_transport = t;
    g_open = true;
    g_room = true;
    return 1;
}

int purr_mp_room_join(const char *code)
{
    purr_mp_close();
    if (!code || !code[0]) return 0;
    purr_transport t = {0};
    purr_address server = {0};
    if (!purr_platform_room_join(code, &t, &server)) return 0;
    g_transport = t;
    g_server = server;
    g_open = true;
    g_room = true;
    return 1;
}

void purr_mp_close(void)
{
    if (g_open && g_transport.close) g_transport.close(g_transport.self);
    reset_state();
}

int purr_mp_is_open(void) { return g_open ? 1 : 0; }
int purr_mp_is_room(void) { return g_room ? 1 : 0; }

uint32_t purr_mp_receive(uint32_t *peer, void *data, uint32_t capacity)
{
    if (peer) *peer = 0;
    if (!g_open || !g_transport.receive) return 0;
    purr_address from = {0};
    uint32_t size = g_transport.receive(g_transport.self, &from, data, capacity);
    if (!size) return 0;
    if (peer) *peer = peer_for(from);
    return size;
}

void purr_mp_send(uint32_t peer, const void *data, uint32_t size)
{
    if (!g_open || !g_transport.send || !data || !size) return;
    if (peer == 0)
    {
        if (g_server.kind == PURR_ADDRESS_NONE) return;
        g_transport.send(g_transport.self, g_server, data, size);
        return;
    }
    if (peer - 1u < MP_MAX_PEERS && g_peers[peer - 1u].used)
        g_transport.send(g_transport.self, g_peers[peer - 1u].addr, data, size);
}

void purr_mp_room_code(char *out, size_t size)
{
    if (!out || !size) return;
    out[0] = '\0';
    if (!g_room) return;
    purr_platform_room_code(out, size);
}

int purr_mp_failed(void)
{
    if (!g_room) return 0;
    return purr_platform_room_failed() ? 1 : 0;
}

const char *purr_mp_why(void)
{
    if (!g_room) return "";
    const char *why = purr_platform_room_why();
    return why ? why : "";
}
