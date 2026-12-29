#ifndef LIGHTS_H
#define LIGHTS_H

#include "editor.h"

#define MAX_LAMPS 32

typedef struct { Vector3 pos; int color; float radius; } Lamp;

typedef struct {
    Lamp lamps[MAX_LAMPS];
    int count, selected;
    bool dragging;
    Shader lit;
    Texture2D glow;
    int locPos, locColor, locCount, locCam;
} Lights;

static const Color LAMP_COLORS[5] = {
    { 255, 190, 110, 255 },
    { 255, 240, 220, 255 },
    { 170, 110, 255, 255 },
    {  90, 200, 255, 255 },
    { 255,  80,  70, 255 },
};

static const char *LIT_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec3 pos; out vec2 uv; out vec4 col;\n"
    "void main(){ pos=vertexPosition; uv=vertexTexCoord; col=vertexColor;\n"
    "  gl_Position=mvp*vec4(vertexPosition,1.0); }\n";

static const char *LIT_FS =
    "#version 330\n"
    "in vec3 pos; in vec2 uv; in vec4 col;\n"
    "uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
    "uniform vec3 lampPos[32]; uniform vec4 lampColor[32];\n"
    "uniform int lampCount; uniform vec3 camPos; uniform int smoothMode;\n"
    "out vec4 finalColor;\n"
    "void main(){\n"
    "  vec4 tx=texture(texture0,uv)*col*colDiffuse; if(tx.a<0.5) discard; vec3 base=tx.rgb;\n"
    "  vec3 n=normalize(cross(dFdx(pos),dFdy(pos)));\n"
    "  vec3 light=vec3(0.28,0.26,0.55);\n"
    "  for(int i=0;i<lampCount;i++){\n"
    "    vec3 d=lampPos[i]-pos; float len=length(d);\n"
    "    float att=clamp(1.0-len/lampColor[i].a,0.0,1.0);\n"
    "    float diff=max(dot(n,d/max(len,0.001)),0.0)*0.7+0.3;\n"
    "    light+=lampColor[i].rgb*att*att*diff*1.8;\n"
    "  }\n"
    "  if(smoothMode==0) light=floor(light*16.0+0.5)/16.0;\n"
    "  float fog=smoothstep(8.0,40.0,distance(camPos,pos));\n"
    "  vec3 c=mix(base*light, vec3(0.06,0.05,0.2), fog);\n"
    "  finalColor=vec4(c,1.0);\n"
    "}\n";

static void LoadLights(Lights *l)
{
    l->lit = LoadShaderFromMemory(LIT_VS, LIT_FS);
    l->locPos = GetShaderLocation(l->lit, "lampPos");
    l->locColor = GetShaderLocation(l->lit, "lampColor");
    l->locCount = GetShaderLocation(l->lit, "lampCount");
    l->locCam = GetShaderLocation(l->lit, "camPos");

    Image img = GenImageGradientRadial(64, 64, 0.0f, WHITE, BLANK);
    l->glow = LoadTextureFromImage(img);
    UnloadImage(img);

    l->selected = -1;
    l->count = 0;
    FILE *f = fopen("lamps.txt", "r");
    if (!f) return;
    Lamp a;
    while (l->count < MAX_LAMPS &&
           fscanf(f, "%f %f %f %d %f", &a.pos.x, &a.pos.y, &a.pos.z,
                  &a.color, &a.radius) == 5)
    {
        if (a.color < 0 || a.color > 4) a.color = 0;
        l->lamps[l->count++] = a;
    }
    fclose(f);
}

static void SaveLamps(const Lights *l)
{
    FILE *f = fopen("lamps.txt", "w");
    if (!f) return;
    for (int i = 0; i < l->count; i++)
        fprintf(f, "%f %f %f %d %f\n", l->lamps[i].pos.x, l->lamps[i].pos.y,
                l->lamps[i].pos.z, l->lamps[i].color, l->lamps[i].radius);
    fclose(f);
}

static float Flicker(int i)
{
    float t = (float)GetTime() + i*3.7f;
    return 0.93f + 0.05f*sinf(t*9.0f)*sinf(t*5.3f) + 0.02f*sinf(t*23.0f);
}

static void ApplyLights(const Lights *l, Vector3 camPos)
{
    Vector3 pos[MAX_LAMPS];
    Vector4 col[MAX_LAMPS];
    for (int i = 0; i < l->count; i++)
    {
        Color c = LAMP_COLORS[l->lamps[i].color];
        float k = Flicker(i)/255.0f;
        pos[i] = l->lamps[i].pos;
        col[i] = Vector4{ c.r*k, c.g*k, c.b*k, l->lamps[i].radius };
    }
    if (l->count > 0)
    {
        SetShaderValueV(l->lit, l->locPos, pos, SHADER_UNIFORM_VEC3, l->count);
        SetShaderValueV(l->lit, l->locColor, col, SHADER_UNIFORM_VEC4, l->count);
    }
    SetShaderValue(l->lit, l->locCount, &l->count, SHADER_UNIFORM_INT);
    SetShaderValue(l->lit, l->locCam, &camPos, SHADER_UNIFORM_VEC3);
}

static void DrawLamps(const Lights *l, Camera3D cam, bool building)
{
    for (int i = 0; i < l->count; i++)
        DrawSphere(l->lamps[i].pos, 0.1f, LAMP_COLORS[l->lamps[i].color]);

    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 0; i < l->count; i++)
        DrawBillboard(cam, l->glow, l->lamps[i].pos, 1.6f*Flicker(i),
                      Fade(LAMP_COLORS[l->lamps[i].color], 0.7f));
    EndBlendMode();
    rlDrawRenderBatchActive();
    rlEnableDepthMask();

    if (building && l->selected >= 0)
    {
        Lamp a = l->lamps[l->selected];
        DrawSphereWires(a.pos, 0.25f, 6, 8, YELLOW);
        DrawSphereWires(a.pos, a.radius, 8, 12, Fade(YELLOW, 0.2f));
    }
}

static Vector3 SurfacePoint(const Editor *e, Ray ray)
{
    float best = 20.0f;
    Vector3 normal = { 0, 1, 0 };
    if (ray.direction.y < -0.01f)
        best = fminf(best, -ray.position.y/ray.direction.y);

    for (int i = 0; i < e->count; i++)
    {
        const Block *b = &e->blocks[i];
        Ray local = { ToLocal(b, ray.position), Turn(ray.direction, -b->yaw) };
        Vector3 h = Vector3Scale(b->size, 0.5f);
        RayCollision c = GetRayCollisionBox(local, BoundingBox{ Vector3Negate(h), h });
        if (c.hit && c.distance > 0 && c.distance < best)
        {
            best = c.distance;
            normal = Turn(c.normal, b->yaw);
        }
    }
    Vector3 p = Vector3Add(ray.position, Vector3Scale(ray.direction, best));
    return Vector3Add(p, Vector3Scale(normal, 0.3f));
}

static void UpdateLamps(Lights *l, Editor *e)
{
    e->skipClick = false;
    Vector2 mouse = GetMousePosition();
    Ray ray = GetScreenToWorldRay(mouse, e->cam);
    bool looking = IsMouseButtonDown(MOUSE_BUTTON_RIGHT);

    if (IsKeyPressed(KEY_L) && l->count < MAX_LAMPS)
    {
        l->lamps[l->count] = Lamp{ SurfacePoint(e, ray), 0, 7.0f };
        l->selected = l->count++;
        ClearSelection(e);
    }
    if (IsKeyPressed(KEY_N)) l->selected = -1;

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !looking && !OverUI(e, mouse))
    {
        l->selected = -1;
        float best = 1e9f;
        for (int i = 0; i < l->count; i++)
        {
            RayCollision c = GetRayCollisionSphere(ray, l->lamps[i].pos, 0.35f);
            if (c.hit && c.distance < best) { best = c.distance; l->selected = i; }
        }
        if (l->selected >= 0)
        {
            l->dragging = true;
            ClearSelection(e);
            e->skipClick = true;
        }
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) l->dragging = false;
    if (l->selected < 0) return;

    Lamp *a = &l->lamps[l->selected];
    Vector2 d = GetMouseDelta();
    if (l->dragging && (d.x != 0 || d.y != 0)) a->pos = SurfacePoint(e, ray);
    if (IsKeyPressed(KEY_C)) a->color = (a->color + 1)%5;
    if (IsKeyPressed(KEY_MINUS)) a->radius = fmaxf(a->radius - 1.0f, 2.0f);
    if (IsKeyPressed(KEY_EQUAL)) a->radius = fminf(a->radius + 1.0f, 25.0f);
    if (IsKeyPressed(KEY_X))
    {
        *a = l->lamps[--l->count];
        l->selected = -1;
        l->dragging = false;
    }
}

static void UnloadLights(Lights *l)
{
    UnloadShader(l->lit);
    UnloadTexture(l->glow);
}

#endif