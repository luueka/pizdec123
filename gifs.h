#ifndef GIFS_H
#define GIFS_H

// Первый кадр грузится сразу, вся анимация декодируется в фоновом потоке.

#include <math.h>
#include <stdio.h>
#include <atomic>
#include <string>
#include <thread>
#include <vector>
#include "raylib.h"

#define MAX_GIFS         32
#define MAX_GIF_FRAMES  512

struct Gif {
    Image img = {};             // все кадры подряд в RGBA8 (заполняет поток)
    Texture2D tex = {};
    int frames = 0, cur = 0;
    float delay[MAX_GIF_FRAMES] = {};
    float total = 0;
    std::thread worker;
    std::atomic<bool> ready{false};
};

static Gif gifs[MAX_GIFS];
static int gifCount = 0;

static void SkipSubBlocks(FILE *f)
{
    int n;
    while ((n = fgetc(f)) > 0) fseek(f, n, SEEK_CUR);
}

// raylib не отдаёт задержки кадров, поэтому читаем их из файла сами
static void ReadGifDelays(const char *path, float *delay, int max)
{
    FILE *f = fopen(path, "rb");
    if (!f) return;
    unsigned char h[13];
    if (fread(h, 1, 13, f) == 13)
    {
        if (h[10] & 0x80) fseek(f, 3*(2 << (h[10] & 7)), SEEK_CUR);
        int frame = 0, c;
        float next = 0.1f;
        while (frame < max && (c = fgetc(f)) != EOF && c != 0x3B)
        {
            if (c == 0x21)              // расширение
            {
                if (fgetc(f) == 0xF9)   // задержка кадра в сотых секунды
                {
                    unsigned char g[5];
                    if (fread(g, 1, 5, f) != 5) break;
                    int cs = g[2] | (g[3] << 8);
                    next = cs < 2 ? 0.1f : cs*0.01f;    // как в браузерах
                }
                SkipSubBlocks(f);
            }
            else if (c == 0x2C)         // сам кадр
            {
                unsigned char d[9];
                if (fread(d, 1, 9, f) != 9) break;
                if (d[8] & 0x80) fseek(f, 3*(2 << (d[8] & 7)), SEEK_CUR);
                fgetc(f);
                SkipSubBlocks(f);
                delay[frame++] = next;
                next = 0.1f;
            }
            else break;
        }
    }
    fclose(f);
}

// Работает в фоне: только память и файл, никакого OpenGL.
// Файл читаем сами: LoadImageAnim проверяет расширение через общие буферы raylib.
static void DecodeGif(Gif *g, std::string path)
{
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return;
    std::vector<unsigned char> data;
    unsigned char chunk[65536];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
        data.insert(data.end(), chunk, chunk + n);
    fclose(f);

    g->img = LoadImageAnimFromMemory(".gif", data.data(), (int)data.size(), &g->frames);
    if (!g->img.data) return;
    if (g->frames > MAX_GIF_FRAMES) g->frames = MAX_GIF_FRAMES;

    for (int i = 0; i < g->frames; i++) g->delay[i] = 0.1f;
    ReadGifDelays(path.c_str(), g->delay, g->frames);
    g->total = 0;
    for (int i = 0; i < g->frames; i++) g->total += g->delay[i];

    g->ready = true;    // после этого поток данные не трогает
}

// Возвращает текстуру с первым кадром, остальные подставит UpdateGifs()
static Texture2D LoadGif(const char *path)
{
    Texture2D none = {};
    if (gifCount >= MAX_GIFS) return none;

    Image first = LoadImage(path);
    if (!first.data) return none;
    ImageFormat(&first, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    Texture2D tex = LoadTextureFromImage(first);
    UnloadImage(first);
    if (tex.id == 0) return none;

    Gif *g = &gifs[gifCount++];
    g->tex = tex;
    g->worker = std::thread(DecodeGif, g, std::string(path));
    return tex;
}

// Вызывать раз в кадр, до отрисовки
static void UpdateGifs(void)
{
    for (int i = 0; i < gifCount; i++)
    {
        Gif *g = &gifs[i];
        if (!g->ready || g->frames < 2) continue;
        if (g->img.width != g->tex.width || g->img.height != g->tex.height) continue;

        float t = (float)fmod(GetTime(), (double)g->total);     // зацикливание
        int frame = 0;
        while (frame < g->frames - 1 && t >= g->delay[frame]) t -= g->delay[frame++];
        if (frame == g->cur) continue;

        g->cur = frame;
        size_t size = (size_t)g->img.width*g->img.height*4;
        UpdateTexture(g->tex, (const unsigned char *)g->img.data + size*frame);
    }
}

// Только потоки и пиксели в памяти: текстуры выгружают редактор и партиклы
static void UnloadGifs(void)
{
    for (int i = 0; i < gifCount; i++)
    {
        if (gifs[i].worker.joinable()) gifs[i].worker.join();
        if (gifs[i].img.data) UnloadImage(gifs[i].img);
        gifs[i].img = Image{};
        gifs[i].ready = false;
        gifs[i].cur = 0;
    }
    gifCount = 0;
}

#endif