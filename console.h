#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "raylib.h"
#include "ui.h"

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
static bool UpdateConsole(Console *c, std::string *out)
{
    if (IsKeyPressed(KEY_F12))
    {
        c->open = !c->open;
        while (GetCharPressed()) {}
        return false;
    }
    if (!c->open) return false;
    if (IsKeyPressed(KEY_ESCAPE)) { c->open = false; return false; }
    for (int ch; (ch = GetCharPressed()) != 0; )
        if (ch >= 32 && ch < 127 && c->input.size() < 90) c->input += (char)ch;
    if (IsKeyPressed(KEY_BACKSPACE) && !c->input.empty()) c->input.pop_back();
    if (IsKeyPressed(KEY_UP)) c->input = c->last;
    if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_V) && GetClipboardText())
        for (const char *s = GetClipboardText(); *s && c->input.size() < 90; s++)
            if (*s >= 32 && *s < 127) c->input += *s;
    if (!IsKeyPressed(KEY_ENTER) || c->input.empty()) return false;
    *out = c->last = c->input;
    c->input.clear();
    Log(c, "> %s", out->c_str());
    return true;
}

static void DrawConsole(const Console *c, Font font)
{
    if (!c->open) return;
    float ui = UiScale(), fs = 18*ui, line = 20*ui;
    float w = fminf(760*ui, GetScreenWidth() - 20.0f);
    float x = (GetScreenWidth() - w)/2, y = GetScreenHeight()*0.55f;
    int rows = (int)((GetScreenHeight() - y - 50*ui)/line);
    if (rows > 10) rows = 10;
    DrawRectangle((int)x, (int)y, (int)w, (int)(line*(rows + 1) + 16*ui), Fade(BLACK, 0.8f));
    int first = (int)c->log.size() - rows;
    for (int i = 0; i < rows; i++)
        if (first + i >= 0)
            DrawTextEx(font, c->log[first + i].c_str(), Vector2{ x + 8*ui, y + 8*ui + i*line }, fs, 1, RAYWHITE);
    DrawTextEx(font, TextFormat("> %s_", c->input.c_str()),
               Vector2{ x + 8*ui, y + 8*ui + rows*line }, fs, 1, YELLOW);
}

#endif