#ifndef PURR_BRIDGE_H
#define PURR_BRIDGE_H

// Тонкая C-обёртка над сетевым слоем фреймворка purr (purr-windows-x64):
//   - purr_platform_udp_open / purr_platform_resolve  — прямой UDP (IP:порт)
//   - purr_platform_room_host / purr_platform_room_join — комнаты по коду через relay PurrLay
// Наружу отдаёт единый интерфейс: открыть/закрыть транспорт, принять/отправить датаграмму.

#include <stdint.h>
#include <stddef.h>

// Формат кодов комнат purr (см. purr/net.h) — продублирован, чтобы не тянуть
// C-заголовки purr в C++ файлы, где живёт raylib.
#ifndef PURR_ROOM_CODE_LETTERS
#define PURR_ROOM_CODE_LETTERS "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"
#endif
#ifndef PURR_ROOM_CODE_LENGTH
#define PURR_ROOM_CODE_LENGTH 6
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Открыть UDP-хост на порту `port` (0 — любой свободный). 1 — успех.
int purr_mp_udp_host(uint16_t port);
// Открыть UDP-клиент (эфемерный порт) и запомнить адрес хоста `address`
// ("127.0.0.1", "localhost:7777", "192.168.1.5:7777"). 1 — успех.
int purr_mp_udp_join(const char *address, uint16_t default_port);

// Открыть комнату-хост через relay. Код появится позже в purr_mp_room_code. 1 — успех.
int purr_mp_room_host(void);
// Войти в комнату с кодом `code`. 1 — транспорт создан (соединение идёт в фоне).
int purr_mp_room_join(const char *code);

// Закрыть текущий транспорт (если открыт).
void purr_mp_close(void);
// Открыт ли транспорт.
int purr_mp_is_open(void);
// 1 — текущий транспорт комната (relay), 0 — UDP.
int purr_mp_is_room(void);

// Принять следующую датаграмму. Возвращает размер (0 — нет данных).
// `*peer` — токен отправителя (используется в purr_mp_send).
uint32_t purr_mp_receive(uint32_t *peer, void *data, uint32_t capacity);
// Отправить датаграмму. `peer` == 0 — хосту (для клиента); для хоста — токен из receive.
void purr_mp_send(uint32_t peer, const void *data, uint32_t size);

// Код комнаты ("" если ещё нет / это UDP).
void purr_mp_room_code(char *out, size_t size);
// 1 — комната/сеть сломалась (для UDP всегда 0).
int purr_mp_failed(void);
// Причина отказа комнаты ("" если неизвестна).
const char *purr_mp_why(void);

#ifdef __cplusplus
}
#endif

#endif
