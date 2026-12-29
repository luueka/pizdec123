#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "raylib.h"
#include "scheme.h"

struct Console {
    bool open = false;
    std::string input, last;
    std::vector<std::string> log;
};

static void Log(Console *c, const char *fmt, ...)
{
    char buf[256];
    va_list a;
    va_start(a, fmt);
    vsnprintf(buf, sizeof buf, fmt, a);
    va_end(a);
    c->log.push_back(buf);
    if (c->log.size() > 100) c->log.erase(c->log.begin());
}

// true: в out лежит введённая команда
static bool UpdateConsole(Console *c, std::string *out, bool canOpen)
{
    if (!c->open)
    {
        if (canOpen && IsKeyPressed(KEY_ENTER) && !IsKeyDown(KEY_LEFT_ALT))
        {
            c->open = true;
            while (GetCharPressed()) {}
        }
        return false;
    }
    if (IsKeyPressed(KEY_ESCAPE)) { c->open = false; return false; }
    for (int ch; (ch = GetCharPressed()) != 0; )
        if (ch >= 32 && ch < 127 && c->input.size() < 90) c->input += (char)ch;
    if (IsKeyPressed(KEY_BACKSPACE) && !c->input.empty()) c->input.pop_back();
    if (IsKeyPressed(KEY_UP)) c->input = c->last;
    if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_V) && GetClipboardText())
        for (const char *s = GetClipboardText(); *s && c->input.size() < 90; s++)
            if (*s >= 32 && *s < 127) c->input += *s;
    if (!IsKeyPressed(KEY_ENTER) || IsKeyDown(KEY_LEFT_ALT)) return false;
    if (c->input.empty()) { c->open = false; return false; }
    *out = c->last = c->input;
    c->input.clear();
    Log(c, "%s", out->c_str());
    return true;
}

static void DrawConsole(const Console *c)
{
    if (!c->open) return;
    float line = SSize() + 2.0f, y = GetScreenHeight()*0.55f;
    float x = GetScreenWidth()/2.0f - SWidth("0")*32;
    int rows = (int)((GetScreenHeight() - y - 60)/line);
    if (rows > 10) rows = 10;
    int first = (int)c->log.size() - rows;
    for (int i = 0; i < rows; i++)
        if (first + i >= 0) SText(c->log[first + i].c_str(), x, y + i*line, RAYWHITE);
    SText(TextFormat("%s_", c->input.c_str()), x, y + rows*line, YELLOW);
}

#endif