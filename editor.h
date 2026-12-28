#ifndef EDITOR_H
#define EDITOR_H

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <filesystem>
#include "rlgl.h"
#include "block.h"
#include "ui.h"

#define MAX_BLOCKS  512
#define MAX_MATS     16
#define MAX_STRUCTS  16
#define SNAP        0.5f
#define MIN_SIZE    0.01f
#define ANGLE_SNAP 15.0f
#define SLOT         56

enum Tool { TOOL_MOVE, TOOL_SIZE, TOOL_ROTATE };

typedef struct {
    Block blocks[MAX_BLOCKS];
    int count;
    bool sel[MAX_BLOCKS];
    Block dragBlocks[MAX_BLOCKS];
    char structs[MAX_STRUCTS][256];
    int structCount, curStruct;
    Texture2D mats[MAX_MATS];
    char names[MAX_MATS][256];
    int matCount, curMat;
    int tool;
    int drag;
    float dragStart;
    Vector3 dragOrigin, dragDir;
    Block dragGizmo;
    Camera3D cam;
    bool skipClick;
} Editor;

static float Snap(float v) { return roundf(v/SNAP)*SNAP; }


static void AddMaterial(Editor *e, const char *path)
{
    if (e->matCount >= MAX_MATS || !FileExists(path)) return;
    Texture2D t = LoadTexture(path);
    if (t.id == 0) return;
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_POINT);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    snprintf(e->names[e->matCount], 256, "%s", path);
    e->mats[e->matCount++] = t;
}

static void LoadMaterials(Editor *e)
{
    AddMaterial(e, "bathroom_tiles.png");
    AddMaterial(e, "grass_tile.png");
    if (DirectoryExists("materials"))
    {
        FilePathList list = LoadDirectoryFiles("materials");
        for (unsigned int i = 0; i < list.count; i++)
            if (IsFileExtension(list.paths[i], ".png")) AddMaterial(e, list.paths[i]);
        UnloadDirectoryFiles(list);
    }
    if (e->matCount == 0)
    {
        Image img = GenImageChecked(64, 64, 32, 32, GRAY, DARKGRAY);
        e->mats[0] = LoadTextureFromImage(img);
        SetTextureWrap(e->mats[0], TEXTURE_WRAP_REPEAT);
        snprintf(e->names[0], 256, "checker");
        e->matCount = 1;
        UnloadImage(img);
    }
}


static void ClearSelection(Editor *e) { memset(e->sel, 0, sizeof(e->sel)); }

static int SelectedCount(const Editor *e)
{
    int n = 0;
    for (int i = 0; i < e->count; i++) n += e->sel[i];
    return n;
}


static int MaxGroup(const Editor *e)
{
    int m = 0;
    for (int i = 0; i < e->count; i++)
        if (e->blocks[i].group > m) m = e->blocks[i].group;
    return m;
}

static void SetSelected(Editor *e, int index, bool value)
{
    int g = e->blocks[index].group;
    e->sel[index] = value;
    if (g == 0) return;
    for (int i = 0; i < e->count; i++)
        if (e->blocks[i].group == g) e->sel[i] = value;
}

static void GroupSelected(Editor *e, int group)
{
    for (int i = 0; i < e->count; i++)
        if (e->sel[i]) e->blocks[i].group = group;
}

static Block Gizmo(const Editor *e)
{
    Block g = {};
    Vector3 lo = { 1e9f, 1e9f, 1e9f }, hi = { -1e9f, -1e9f, -1e9f };
    int n = SelectedCount(e);
    for (int i = 0; i < e->count; i++)
    {
        if (!e->sel[i]) continue;
        const Block *b = &e->blocks[i];
        if (n == 1) return *b;
        float cs = fabsf(cosf(b->yaw*DEG2RAD)), sn = fabsf(sinf(b->yaw*DEG2RAD));
        Vector3 h = { (b->size.x*cs + b->size.z*sn)/2, b->size.y/2,
                      (b->size.x*sn + b->size.z*cs)/2 };
        lo = Vector3Min(lo, Vector3Subtract(b->center, h));
        hi = Vector3Max(hi, Vector3Add(b->center, h));
    }
    g.center = Vector3Scale(Vector3Add(lo, hi), 0.5f);
    g.size = Vector3Subtract(hi, lo);
    return g;
}


static void WriteBlock(FILE *f, const Editor *e, const Block *b, Vector3 origin)
{
    Vector3 p = Vector3Subtract(b->center, origin);
    fprintf(f, "g=%d %f %f %f %f %f %f %f %d %f %s\n", b->group, p.x, p.y, p.z,
            b->size.x, b->size.y, b->size.z,
            b->yaw, (int)b->stretch, b->tile, e->names[b->mat]);
}

static bool ReadBlock(const char *line, const Editor *e, Block *out)
{
    float v[9];
    int stretch = 0;
    char name[256];
    int group = 0, skip = 0;
    if (sscanf(line, "g=%d %n", &group, &skip) == 1) line += skip;
    int n = sscanf(line, "%f %f %f %f %f %f %f %d %f %255[^\r\n]",
                   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6],
                   &stretch, &v[8], name);
    Block b = {};
    b.tile = 2.0f;
    if (n == 10)
    {
        b.center = Vector3{ v[0], v[1], v[2] };
        b.size = Vector3{ v[3], v[4], v[5] };
        b.yaw = v[6];
        b.stretch = stretch != 0;
        b.tile = v[8];
        for (int i = 0; i < e->matCount; i++)
            if (strcmp(name, e->names[i]) == 0) b.mat = i;
    }
    else if (sscanf(line, "%f %f %f %f %f %f",
                    &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6)
    {
        b.center = Vector3{ (v[0]+v[3])/2, (v[1]+v[4])/2, (v[2]+v[5])/2 };
        b.size = Vector3{ v[3]-v[0], v[4]-v[1], v[5]-v[2] };
    }
    else return false;
    b.group = group;
    *out = b;
    return true;
}

static void SaveLevel(const Editor *e)
{
    FILE *f = fopen("level.txt", "w");
    if (!f) return;
    for (int i = 0; i < e->count; i++)
        WriteBlock(f, e, &e->blocks[i], Vector3{ 0, 0, 0 });
    fclose(f);
}

static void AppendBlocks(Editor *e, const char *path, Vector3 offset, bool asGroup)
{
    FILE *f = fopen(path, "r");
    if (!f) return;
    ClearSelection(e);
    int group = MaxGroup(e) + 1;
    char line[512];
    Block b;
    while (e->count < MAX_BLOCKS && fgets(line, sizeof(line), f))
    {
        if (!ReadBlock(line, e, &b)) continue;
        b.center = Vector3Add(b.center, offset);
        if (asGroup) b.group = group;
        e->sel[e->count] = true;
        e->blocks[e->count++] = b;
    }
    fclose(f);
}


static void ScanStructures(Editor *e)
{
    e->structCount = 0;
    if (!DirectoryExists("structures")) return;
    FilePathList list = LoadDirectoryFiles("structures");
    for (unsigned int i = 0; i < list.count && e->structCount < MAX_STRUCTS; i++)
        if (IsFileExtension(list.paths[i], ".txt"))
            snprintf(e->structs[e->structCount++], 256, "%s", list.paths[i]);
    UnloadDirectoryFiles(list);
    if (e->curStruct >= e->structCount) e->curStruct = 0;
}

static void SaveStructure(Editor *e)
{
    if (SelectedCount(e) == 0) return;
    std::filesystem::create_directory("structures");

    Block g = Gizmo(e);
    Vector3 origin = { g.center.x, g.center.y - g.size.y/2, g.center.z };

    char path[64];
    for (int n = 1; ; n++)
    {
        snprintf(path, sizeof(path), "structures/struct%d.txt", n);
        if (!FileExists(path)) break;
    }
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < e->count; i++)
        if (e->sel[i]) WriteBlock(f, e, &e->blocks[i], origin);
    fclose(f);
    ScanStructures(e);
}

static void LoadLevel(Editor *e)
{
    e->count = 0;
    e->drag = -1;
    AppendBlocks(e, "level.txt", Vector3{ 0, 0, 0 }, false);
    ClearSelection(e);
    ScanStructures(e);
}


static void DrawBlock(const Block *b, Texture2D tex, Color tint)
{

    static const float c[6][4][3] = {
        { {-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1} },
        { { 1,-1,-1}, {-1,-1,-1}, {-1, 1,-1}, { 1, 1,-1} },
        { { 1,-1, 1}, { 1,-1,-1}, { 1, 1,-1}, { 1, 1, 1} },
        { {-1,-1,-1}, {-1,-1, 1}, {-1, 1, 1}, {-1, 1,-1} },
        { {-1, 1, 1}, { 1, 1, 1}, { 1, 1,-1}, {-1, 1,-1} },
        { {-1,-1,-1}, { 1,-1,-1}, { 1,-1, 1}, {-1,-1, 1} },
    };
    const float uv[4][2] = { {0,1}, {1,1}, {1,0}, {0,0} };
    const float light[6] = { 0.85f, 0.7f, 0.75f, 0.65f, 1.0f, 0.5f };
    Vector3 s = b->size;

    rlCheckRenderBatchLimit(24);
    rlPushMatrix();
    rlTranslatef(b->center.x, b->center.y, b->center.z);
    rlRotatef(b->yaw, 0, 1, 0);
    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    for (int f = 0; f < 6; f++)
    {
        float w = (f == 2 || f == 3) ? s.z : s.x;
        float h = (f >= 4) ? s.z : s.y;
        float ku = b->stretch ? 1.0f : w/b->tile;
        float kv = b->stretch ? 1.0f : h/b->tile;
        rlColor4ub(tint.r*light[f], tint.g*light[f], tint.b*light[f], 255);
        for (int i = 0; i < 4; i++)
        {
            rlTexCoord2f(uv[i][0]*ku, uv[i][1]*kv);
            rlVertex3f(c[f][i][0]*s.x/2, c[f][i][1]*s.y/2, c[f][i][2]*s.z/2);
        }
    }
    rlEnd();
    rlSetTexture(0);
    rlPopMatrix();
}


static void Arrow(const Editor *e, const Block *bl, int i,
                  Vector3 *a, Vector3 *b, Vector3 *dir)
{
    int k = i/2;
    float side = (i%2) ? 1.0f : -1.0f;
    Vector3 axis = { 0 };
    (&axis.x)[k] = 1.0f;
    if (e->tool == TOOL_SIZE) axis = Turn(axis, bl->yaw);

    float half = (&bl->size.x)[k]/2;
    if (e->tool == TOOL_MOVE && k != 1)
    {
        float cs = fabsf(cosf(bl->yaw*DEG2RAD)), sn = fabsf(sinf(bl->yaw*DEG2RAD));
        half = (k == 0) ? (bl->size.x*cs + bl->size.z*sn)/2
                        : (bl->size.x*sn + bl->size.z*cs)/2;
    }
    float len = Vector3Distance(e->cam.position, bl->center)*0.12f;
    *dir = axis;
    *a = Vector3Add(bl->center, Vector3Scale(axis, side*half));
    *b = Vector3Add(*a, Vector3Scale(axis, side*len));
}

static float RingRadius(const Block *b)
{
    return sqrtf(b->size.x*b->size.x + b->size.z*b->size.z)/2 + 0.5f;
}

static bool AxisParam(Vector3 origin, Vector3 a, Ray ray, float *t)
{
    Vector3 w = Vector3Subtract(origin, ray.position);
    float k = Vector3DotProduct(a, ray.direction);
    float denom = 1.0f - k*k;
    if (denom < 0.02f) return false;
    *t = (k*Vector3DotProduct(ray.direction, w) - Vector3DotProduct(a, w))/denom;
    return true;
}

static bool RingParam(Vector3 c, Ray ray, float *angle, float *radius)
{
    if (fabsf(ray.direction.y) < 0.05f) return false;
    float d = (c.y - ray.position.y)/ray.direction.y;
    if (d < 0) return false;
    Vector3 p = Vector3Add(ray.position, Vector3Scale(ray.direction, d));
    *angle = atan2f(-(p.z - c.z), p.x - c.x)*RAD2DEG;
    *radius = sqrtf((p.x - c.x)*(p.x - c.x) + (p.z - c.z)*(p.z - c.z));
    return true;
}

// Слоты материалов: внизу слева, при нехватке ширины переносятся на ряд выше.
static Rectangle Slot(int i)
{
    float s = UiScale(), sz = SLOT*s, step = sz + 8.0f*s, margin = 20.0f*s;
    float sw = (float)GetScreenWidth();
    int cols = (int)((sw - margin*2 + 8.0f*s)/step);
    if (cols < 1) cols = 1;
    int row = i/cols, col = i%cols;
    return Rectangle{ margin + col*step, (float)GetScreenHeight() - margin - sz - row*step,
                      sz, sz };
}

// Слот структуры; false — если список уже не помещается в окно.
static bool StructSlot(int i, Rectangle *out)
{
    float s = UiScale();
    float y = 140.0f*s + i*30.0f*s;
    if (y + 26.0f*s > (float)GetScreenHeight() - 20.0f*s) return false;
    *out = Rectangle{ (float)GetScreenWidth() - 180.0f*s, y, 160.0f*s, 26.0f*s };
    return true;
}

static bool OverUI(const Editor *e, Vector2 m)
{
    for (int i = 0; i < e->matCount; i++)
        if (CheckCollisionPointRec(m, Slot(i))) return true;
    for (int i = 0; i < e->structCount; i++)
    {
        Rectangle r;
        if (StructSlot(i, &r) && CheckCollisionPointRec(m, r)) return true;
    }
    return false;
}

static bool StartDrag(Editor *e, Ray ray)
{
    if (SelectedCount(e) == 0) return false;
    Block g = Gizmo(e);
    bool hit = false;

    if (e->tool == TOOL_ROTATE)
    {
        float ang, rad, r = RingRadius(&g);
        if (RingParam(g.center, ray, &ang, &rad) && fabsf(rad - r) <= 0.2f*r)
        {
            e->drag = 6;
            e->dragStart = ang;
            hit = true;
        }
    }
    else for (int i = 0; i < 6 && !hit; i++)
    {
        Vector3 a, b, dir;
        Arrow(e, &g, i, &a, &b, &dir);
        float len = Vector3Distance(a, b);
        if (GetRayCollisionSphere(ray, Vector3Lerp(a, b, 0.75f), len*0.25f).hit &&
            AxisParam(a, dir, ray, &e->dragStart))
        {
            e->drag = i;
            e->dragOrigin = a;
            e->dragDir = dir;
            hit = true;
        }
    }

    if (hit)
    {
        e->dragGizmo = g;
        memcpy(e->dragBlocks, e->blocks, sizeof(Block)*e->count);
    }
    return hit;
}

static void Pick(Editor *e, Ray ray, bool add)
{
    float best = 1e9f;
    int found = -1;
    for (int i = 0; i < e->count; i++)
    {
        const Block *b = &e->blocks[i];
        Ray local = { ToLocal(b, ray.position), Turn(ray.direction, -b->yaw) };
        Vector3 h = Vector3Scale(b->size, 0.5f);
        RayCollision c = GetRayCollisionBox(local, BoundingBox{ Vector3Negate(h), h });
        if (c.hit && c.distance < best) { best = c.distance; found = i; }
    }
    if (!add) ClearSelection(e);
    if (found >= 0) SetSelected(e, found, add ? !e->sel[found] : true);
}

static void Drag(Editor *e, Ray ray)
{
    Block g = e->dragGizmo;
    bool group = SelectedCount(e) > 1;
    bool snap = IsKeyDown(KEY_LEFT_SHIFT);
    int k = e->drag/2;
    float side = (e->drag%2) ? 1.0f : -1.0f;
    float t, rad, d;

    if (e->drag == 6)
    {
        if (!RingParam(g.center, ray, &t, &rad)) return;
        d = Wrap(t - e->dragStart, -180.0f, 180.0f);
        if (snap) d = roundf(d/ANGLE_SNAP)*ANGLE_SNAP;
    }
    else
    {
        if (!AxisParam(e->dragOrigin, e->dragDir, ray, &t)) return;
        d = t - e->dragStart;
        if (snap) d = Snap(d);
    }

    for (int i = 0; i < e->count; i++)
    {
        if (!e->sel[i]) continue;
        Block b = e->dragBlocks[i];

        if (e->drag == 6)
        {
            b.center = Vector3Add(g.center, Turn(Vector3Subtract(b.center, g.center), d));
            b.yaw = Wrap(b.yaw + d, 0.0f, 360.0f);
        }
        else if (e->tool == TOOL_MOVE)
            b.center = Vector3Add(b.center, Vector3Scale(e->dragDir, d));
        else if (!group)
        {
            float *size = &(&b.size.x)[k];
            float grow = fmaxf(d*side, MIN_SIZE - *size);
            *size += grow;
            b.center = Vector3Add(b.center, Vector3Scale(e->dragDir, side*grow/2));
        }
        else
        {
            float extent = fmaxf((&g.size.x)[k], MIN_SIZE);
            float f = fmaxf(extent + d*side, MIN_SIZE)/extent;
            float anchor = (&g.center.x)[k] - side*extent/2;
            float *pos = &(&b.center.x)[k];
            *pos = anchor + (*pos - anchor)*f;

            Vector3 s = { 1, 1, 1 };
            (&s.x)[k] = f;
            Vector3 lx = Turn(Vector3{ 1, 0, 0 }, b.yaw);
            Vector3 lz = Turn(Vector3{ 0, 0, 1 }, b.yaw);
            b.size.x = fmaxf(b.size.x*Vector3Length(Vector3Multiply(lx, s)), MIN_SIZE);
            b.size.y = fmaxf(b.size.y*s.y, MIN_SIZE);
            b.size.z = fmaxf(b.size.z*Vector3Length(Vector3Multiply(lz, s)), MIN_SIZE);
        }
        e->blocks[i] = b;
    }
}

static Vector3 GroundPoint(Ray ray)
{
    float dist = 6.0f;
    if (ray.direction.y < -0.05f)
        dist = fminf(-ray.position.y/ray.direction.y, 20.0f);
    Vector3 p = Vector3Add(ray.position, Vector3Scale(ray.direction, dist));
    return Vector3{ Snap(p.x), fmaxf(0.0f, Snap(p.y)), Snap(p.z) };
}

static void UpdateEditor(Editor *e)
{
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) DisableCursor();
    if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) EnableCursor();
    bool looking = IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL);
    bool shift = IsKeyDown(KEY_LEFT_SHIFT);

    float speed = 8.0f*GetFrameTime();
    Vector3 move = { 0 }, rot = { 0 };
    if (!ctrl)
    {
        move.x = (IsKeyDown(KEY_W) - IsKeyDown(KEY_S))*speed;
        move.y = (IsKeyDown(KEY_D) - IsKeyDown(KEY_A))*speed;
        move.z = (IsKeyDown(KEY_E) - IsKeyDown(KEY_Q))*speed;
    }
    if (looking)
    {
        Vector2 m = GetMouseDelta();
        rot = Vector3{ m.x*0.17f, m.y*0.17f, 0.0f };
    }
    UpdateCameraPro(&e->cam, move, rot, 0.0f);

    Vector2 mouse = GetMousePosition();
    Ray ray = GetScreenToWorldRay(mouse, e->cam);
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !looking;

    if (IsKeyPressed(KEY_R)) { e->tool = (e->tool + 1)%3; e->drag = -1; }
    if (ctrl && IsKeyPressed(KEY_A))
        for (int i = 0; i < e->count; i++) e->sel[i] = true;

    int chosen = -1;
    for (int i = 0; i < e->matCount; i++)
    {
        if (i < 9 && IsKeyPressed(KEY_ONE + i)) chosen = i;
        if (click && CheckCollisionPointRec(mouse, Slot(i))) chosen = i;
    }
    if (chosen >= 0)
    {
        e->curMat = chosen;
        for (int i = 0; i < e->count; i++)
            if (e->sel[i]) e->blocks[i].mat = chosen;
    }

    if (ctrl && IsKeyPressed(KEY_G) && SelectedCount(e) > 1)
        GroupSelected(e, MaxGroup(e) + 1);
    if (ctrl && IsKeyPressed(KEY_U)) GroupSelected(e, 0);
    if (!ctrl && IsKeyPressed(KEY_G)) SaveStructure(e);
    for (int i = 0; i < e->structCount; i++)
    {
        Rectangle r;
        if (click && StructSlot(i, &r) && CheckCollisionPointRec(mouse, r)) e->curStruct = i;
    }
    if (IsKeyPressed(KEY_B) && e->structCount > 0)
    {
        AppendBlocks(e, e->structs[e->curStruct], GroundPoint(ray), true);
        e->drag = -1;
    }

    if (IsKeyPressed(KEY_N) && e->count < MAX_BLOCKS)
    {
        Block b = {};
        b.center = GroundPoint(ray);
        b.center.y += 1.0f;
        b.size = Vector3{ 2, 2, 2 };
        b.mat = e->curMat;
        b.tile = 2.0f;
        ClearSelection(e);
        e->sel[e->count] = true;
        e->blocks[e->count++] = b;
        e->drag = -1;
    }

    for (int i = 0; i < e->count; i++)
    {
        if (!e->sel[i]) continue;
        Block *b = &e->blocks[i];
        if (IsKeyPressed(KEY_T)) b->stretch = !b->stretch;
        if (IsKeyPressed(KEY_LEFT_BRACKET)) b->tile = fmaxf(b->tile/2, 0.25f);
        if (IsKeyPressed(KEY_RIGHT_BRACKET)) b->tile = fminf(b->tile*2, 16.0f);
    }

    if (ctrl && IsKeyPressed(KEY_D) && SelectedCount(e) > 0)
    {
        float shiftX = Gizmo(e).size.x;
        int old = e->count;
        int groupShift = MaxGroup(e);
        for (int i = 0; i < old && e->count < MAX_BLOCKS; i++)
        {
            if (!e->sel[i]) continue;
            Block copy = e->blocks[i];
            copy.center.x += shiftX;
            if (copy.group) copy.group += groupShift;
            e->sel[i] = false;
            e->sel[e->count] = true;
            e->blocks[e->count++] = copy;
        }
        e->drag = -1;
    }

    if (IsKeyPressed(KEY_DELETE) || IsKeyPressed(KEY_BACKSPACE))
    {
        int n = 0;
        for (int i = 0; i < e->count; i++)
            if (!e->sel[i]) e->blocks[n++] = e->blocks[i];
        e->count = n;
        ClearSelection(e);
        e->drag = -1;
    }

    if (click && !e->skipClick && !OverUI(e, mouse))
        if (!StartDrag(e, ray)) Pick(e, ray, shift);

    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) e->drag = -1;
    if (e->drag >= 0) Drag(e, ray);
}

static void DrawOutline(const Block *b, Color color)
{
    rlPushMatrix();
    rlTranslatef(b->center.x, b->center.y, b->center.z);
    rlRotatef(b->yaw, 0, 1, 0);
    DrawCubeWiresV(Vector3{ 0, 0, 0 }, b->size, color);
    rlPopMatrix();
}

static void DrawEditorGizmo(const Editor *e)
{
    DrawGrid(40, 1.0f);
    if (SelectedCount(e) == 0) return;
    Block g = Gizmo(e);

    rlDrawRenderBatchActive();
    rlDisableDepthTest();

    for (int i = 0; i < e->count; i++)
        if (e->sel[i]) DrawOutline(&e->blocks[i], YELLOW);
    if (SelectedCount(e) > 1) DrawOutline(&g, ORANGE);

    if (e->tool == TOOL_ROTATE)
    {
        float r = RingRadius(&g);
        for (int i = 0; i < 48; i++)
        {
            Vector3 p = Vector3Add(g.center, Turn(Vector3{ r, 0, 0 }, i*7.5f));
            Vector3 q = Vector3Add(g.center, Turn(Vector3{ r, 0, 0 }, (i + 1)*7.5f));
            DrawCylinderEx(p, q, 0.05f, 0.05f, 6, GREEN);
        }
        DrawSphere(Vector3Add(g.center, Turn(Vector3{ r, 0, 0 }, g.yaw)), 0.18f, GREEN);
    }
    else
    {
        const Color colors[3] = { RED, GREEN, BLUE };
        for (int i = 0; i < 6; i++)
        {
            Vector3 a, c, dir;
            Arrow(e, &g, i, &a, &c, &dir);
            float len = Vector3Distance(a, c);
            Vector3 mid = Vector3Lerp(a, c, 0.65f);
            DrawCylinderEx(a, mid, len*0.04f, len*0.04f, 8, colors[i/2]);
            if (e->tool == TOOL_SIZE) DrawSphere(c, len*0.14f, colors[i/2]);
            else DrawCylinderEx(mid, c, len*0.14f, 0.0f, 10, colors[i/2]);
        }
    }

    rlDrawRenderBatchActive();
    rlEnableDepthTest();
}

static void DrawEditorUI(const Editor *e)
{
    float s = UiScale();
    const char *tools[3] = { "BUILD: MOVE", "BUILD: SIZE", "BUILD: ROTATE" };
    DrawText(tools[e->tool], (int)(20*s), (int)(14*s), (int)(30*s), YELLOW);
    const char *hints[6] = {
        "N new  R tool  Shift+click multi  Ctrl+A all",
        "Ctrl+D copy  Del remove  Shift+drag snap",
        "Ctrl+G group  Ctrl+U ungroup  G save structure",
        "B place  T tile/stretch  [ ] tile size",
        "RMB look  WASD/QE fly  1-9 material",
        "L lamp  C color  -/= radius  Tab play",
    };
    for (int i = 0; i < 6; i++)
        DrawText(hints[i], (int)(20*s), (int)((50 + i*20)*s), (int)(17*s), RAYWHITE);
    DrawText(TextFormat("Selected: %d", SelectedCount(e)), (int)(20*s), (int)(174*s), (int)(19*s), SKYBLUE);

    if (e->structCount > 0)
        DrawText("Structures", (int)(GetScreenWidth() - 180*s), (int)(112*s), (int)(19*s), RAYWHITE);
    for (int i = 0; i < e->structCount; i++)
    {
        Rectangle r;
        if (!StructSlot(i, &r)) break;
        DrawRectangleRec(r, Fade(i == e->curStruct ? YELLOW : GRAY, 0.6f));
        DrawText(GetFileNameWithoutExt(e->structs[i]), (int)(r.x + 8*s), (int)(r.y + 4*s), (int)(17*s), BLACK);
    }
    for (int i = 0; i < e->matCount; i++)
    {
        Texture2D t = e->mats[i];
        Rectangle r = Slot(i);
        DrawTexturePro(t, Rectangle{ 0, 0, (float)t.width, (float)t.height }, r,
                       Vector2{ 0, 0 }, 0.0f, WHITE);
        DrawRectangleLinesEx(r, i == e->curMat ? 4.0f*s : 1.0f*s,
                             i == e->curMat ? YELLOW : GRAY);
    }
}

static void UnloadEditor(Editor *e)
{
    for (int i = 0; i < e->matCount; i++) UnloadTexture(e->mats[i]);
}

#endif