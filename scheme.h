#ifndef SCHEME_H
#define SCHEME_H
// Шрифты из ClientScheme.res, как в Garry's Mod. Файл кладётся рядом с игрой.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <string>
#include <vector>
#include "raylib.h"
#include "ui.h"

struct Kv { std::string key, val; std::vector<Kv> kids; };
struct SchemeDef { std::string name, face; int tall, weight; bool outline, shadow, fixed; };

static std::vector<SchemeDef> schemeDefs;
static std::map<std::string, Font> schemeCache;
static std::string uiFontName = "BudgetLabel";

static std::string Lower(std::string s) { for (char &c : s) c = (char)tolower((unsigned char)c); return s; }

static std::string KvToken(const char *&p, bool &quoted)
{
    quoted = false;
    for (;;)
    {
        while (*p && isspace((unsigned char)*p)) p++;
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        break;
    }
    std::string t;
    if (*p == '{' || *p == '}') t = *p++;
    else if (*p == '"')
    {
        quoted = true;
        for (p++; *p && *p != '"'; p++) t += *p;
        if (*p) p++;
    }
    else while (*p && !isspace((unsigned char)*p) && *p != '{' && *p != '}' && *p != '"') t += *p++;
    return t;
}

// [$WIN32] истинно, прочие платформы ложны, '!' переворачивает
static bool KvCond(const std::string &c)
{
    bool win = c.find("$WIN") != std::string::npos;
    return c.find('!') != std::string::npos ? !win : win;
}

static void KvParse(const char *&p, std::vector<Kv> &out)
{
    bool q;
    while (*p)
    {
        std::string key = KvToken(p, q);
        if (key.empty() && !q) break;
        if (key == "}" && !q) return;
        if (!q && key[0] == '[') { if (!KvCond(key) && !out.empty()) out.pop_back(); continue; }
        Kv kv; kv.key = key;
        std::string v = KvToken(p, q);
        bool keep = true;
        while (!q && !v.empty() && v[0] == '[') { keep = keep && KvCond(v); v = KvToken(p, q); }
        if (v == "{" && !q) KvParse(p, kv.kids);
        else kv.val = v;
        if (keep) out.push_back(kv);
    }
}

static const Kv *KvFind(const std::vector<Kv> &v, const char *key)
{
    for (const Kv &k : v)
    {
        if (Lower(k.key) == key) return &k;
        if (const Kv *r = KvFind(k.kids, key)) return r;
    }
    return nullptr;
}

static std::string KvGet(const Kv &n, const char *key, const char *def)
{
    for (const Kv &k : n.kids) if (Lower(k.key) == key) return k.val;
    return def;
}

static void LoadScheme(void)
{
    const char *paths[] = { "ClientScheme.res", "resource/ClientScheme.res" };
    int screen = GetMonitorHeight(GetCurrentMonitor());
    for (const char *path : paths)
    {
        if (!FileExists(path)) continue;
        char *text = LoadFileText(path);
        if (!text) continue;
        std::vector<Kv> root;
        const char *p = text;
        KvParse(p, root);
        UnloadFileText(text);
        const Kv *fonts = KvFind(root, "fonts");
        if (!fonts) continue;
        for (const Kv &f : fonts->kids)
        {
            if (f.kids.empty()) continue;
            const Kv *best = &f.kids[0];
            for (const Kv &e : f.kids)
            {
                int lo = 0, hi = 0;
                if (sscanf(KvGet(e, "yres", "").c_str(), "%d %d", &lo, &hi) == 2 &&
                    screen >= lo && screen <= hi) { best = &e; break; }
            }
            schemeDefs.push_back({ f.key, KvGet(*best, "name", "Courier New"),
                atoi(KvGet(*best, "tall", "14").c_str()), atoi(KvGet(*best, "weight", "400").c_str()),
                KvGet(*best, "outline", "0") == "1", KvGet(*best, "dropshadow", "0") == "1",
                !KvGet(*best, "yres", "").empty() });
        }
        break;
    }
}

static SchemeDef FindDef(const std::string &name)
{
    for (const SchemeDef &d : schemeDefs) if (Lower(d.name) == Lower(name)) return d;
    return { "BudgetLabel", "Courier New", 14, 400, true, false, false };
}

static std::string FacePath(const std::string &face, bool bold)
{
    static const char *table[][3] = {
        { "courier new", "cour", "courbd" }, { "verdana", "verdana", "verdanab" },
        { "tahoma", "tahoma", "tahomabd" }, { "arial", "arial", "arialbd" },
        { "trebuchet ms", "trebuc", "trebucbd" }, { "times new roman", "times", "timesbd" },
        { "lucida console", "lucon", "lucon" }, { "marlett", "marlett", "marlett" } };
    for (auto &t : table)
        if (Lower(face) == t[0]) return std::string("C:/Windows/Fonts/") + t[bold ? 2 : 1] + ".ttf";
    return "fonts/" + face + ".ttf";      // свои шрифты (HL2MP, Roboto...) класть в fonts/
}

// шрифт из схемы нужного размера, грузится при первом обращении
static Font SchemeFontAt(const std::string &name, int size)
{
    SchemeDef d = FindDef(name);
    std::string path = FacePath(d.face, d.weight >= 600);
    std::string key = path + std::to_string(size);
    auto it = schemeCache.find(key);
    if (it != schemeCache.end()) return it->second;
    Font f = FileExists(path.c_str()) ? LoadFontEx(path.c_str(), size, nullptr, 0) : GetFontDefault();
    SetTextureFilter(f.texture, TEXTURE_FILTER_POINT);
    return schemeCache[key] = f;
}

static int SSize(void)
{
    SchemeDef d = FindDef(uiFontName);
    return (int)(d.tall*(d.fixed ? 1.0f : UiScale()) + 0.5f);
}

static float SWidth(const char *t) { return MeasureTextEx(SchemeFontAt(uiFontName, SSize()), t, (float)SSize(), 0).x; }

static void SText(const char *t, float x, float y, Color color)
{
    SchemeDef d = FindDef(uiFontName);
    int s = SSize();
    Font f = SchemeFontAt(uiFontName, s);
    Vector2 p = { (float)(int)x, (float)(int)y };
    if (d.outline)
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++)
                if (dx || dy) DrawTextEx(f, t, Vector2{ p.x + dx, p.y + dy }, (float)s, 0, BLACK);
    if (d.shadow) DrawTextEx(f, t, Vector2{ p.x + 1, p.y + 1 }, (float)s, 0, BLACK);
    DrawTextEx(f, t, p, (float)s, 0, color);
}

static void LoadingFrame(int dots)
{
    const char *d[4] = { "", ".", "..", "..." };
    BeginDrawing();
        ClearBackground(BLACK);
        SText(TextFormat("loading%s", d[dots%4]),
              GetScreenWidth() - SWidth("loading...") - 24, GetScreenHeight() - SSize() - 20.0f, WHITE);
    EndDrawing();
}

static void UnloadScheme(void)
{
    for (auto &f : schemeCache)
        if (f.second.texture.id != GetFontDefault().texture.id) UnloadFont(f.second);
    schemeCache.clear();
}

#endif