#ifndef MAPS_H
#define MAPS_H
// Карта "main" лежит в корне проекта, остальные в maps/<имя>/

#include <string>
#include "editor.h"
#include "lights.h"
#include "particles.h"

static std::string curMap = "main";

static std::string MapFile(const char *file)
{
    return curMap == "main" ? std::string(file) : "maps/" + curMap + "/" + file;
}

static void SaveMap(const Editor *e, const Lights *l, const Particles *p)
{
    if (curMap != "main") std::filesystem::create_directories("maps/" + curMap);
    if (FILE *f = fopen(MapFile("level.txt").c_str(), "w"))
    {
        for (int i = 0; i < e->count; i++) WriteBlock(f, e, &e->blocks[i], Vector3{ 0, 0, 0 });
        fclose(f);
    }
    if (FILE *f = fopen(MapFile("lamps.txt").c_str(), "w"))
    {
        for (int i = 0; i < l->count; i++)
            fprintf(f, "%f %f %f %d %f\n", l->lamps[i].pos.x, l->lamps[i].pos.y,
                    l->lamps[i].pos.z, l->lamps[i].color, l->lamps[i].radius);
        fclose(f);
    }
    if (FILE *f = fopen(MapFile("particles.txt").c_str(), "w"))
    {
        for (int i = 0; i < p->count; i++)
            fprintf(f, "%f %f %f %d %f %s\n", p->list[i].pos.x, p->list[i].pos.y, p->list[i].pos.z,
                    p->list[i].anim, p->list[i].size, p->list[i].tex);
        fclose(f);
    }
}

static void LoadMap(Editor *e, Lights *l, Particles *p)
{
    e->count = 0;
    e->drag = -1;
    AppendBlocks(e, MapFile("level.txt").c_str(), Vector3{ 0, 0, 0 }, false);
    ClearSelection(e);

    l->count = 0; l->selected = -1; l->dragging = false;
    if (FILE *f = fopen(MapFile("lamps.txt").c_str(), "r"))
    {
        Lamp a;
        while (l->count < MAX_LAMPS &&
               fscanf(f, "%f %f %f %d %f", &a.pos.x, &a.pos.y, &a.pos.z, &a.color, &a.radius) == 5)
        {
            if (a.color < 0 || a.color > 4) a.color = 0;
            l->lamps[l->count++] = a;
        }
        fclose(f);
    }

    p->count = 0; p->selected = -1; p->dragging = false;
    if (FILE *f = fopen(MapFile("particles.txt").c_str(), "r"))
    {
        Emitter m;
        while (p->count < MAX_EMITTERS &&
               fscanf(f, "%f %f %f %d %f %63[^\r\n]", &m.pos.x, &m.pos.y, &m.pos.z,
                      &m.anim, &m.size, m.tex) == 6)
        {
            if (m.anim < 0 || m.anim >= ANIM_TOTAL) m.anim = 0;
            p->list[p->count++] = m;
        }
        fclose(f);
    }
}

#endif