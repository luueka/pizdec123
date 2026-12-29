#include <stdlib.h>
#include <string.h>
#include "raylib.h"
#include "ui.h"
#include "hands.h"
#include "player.h"
#include "editor.h"
#include "lights.h"
#include "inventory.h"
#include "offhand.h"
#include "particles.h"
#include "ragdoll.h"
#include "multiplayer.h"
#include "console.h"
#include "scheme.h"
#include "maps.h"
#include "buildui.h"
#include "effects.h"

int main()
{
    const int gameW = 640, gameH = 360;

    // вертикальная синхронизация вместо жёсткого лимита кадров
    SetConfigFlags(FLAG_VSYNC_HINT);
    InitWindow(1280, 720, "retro");
    DisableCursor();

    LoadScheme();
    int step = 0;
    auto loading = [&]() { LoadingFrame(step++); };
    loading();

    RenderTexture2D rt = LoadRenderTexture(gameW, gameH);
    RenderTexture2D handRT = LoadRenderTexture(gameW, gameH);
    RenderTexture2D hiRT = {};          // гладкий режим
    SetTextureFilter(rt.texture, TEXTURE_FILTER_POINT);
    SetTextureFilter(handRT.texture, TEXTURE_FILTER_POINT);
    Shader dither = LoadShader(nullptr, "dither.fs");
    loading();
    Hands hands = LoadHands();

    Camera3D cam = {};
    cam.position = Vector3{ 0.0f, EYE_HEIGHT, 6.0f };
    cam.target = Vector3{ 0.0f, EYE_HEIGHT, 0.0f };
    cam.up = Vector3{ 0.0f, 1.0f, 0.0f };
    cam.fovy = 75.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    loading();
    Texture2D grass = LoadTexture("grass_tile.png");
    GenTextureMipmaps(&grass);
    SetTextureFilter(grass, TEXTURE_FILTER_POINT);
    SetTextureWrap(grass, TEXTURE_WRAP_REPEAT);

    const float groundSize = 40.0f;
    const float tileSize = 2.0f;

    Mesh mesh = GenMeshPlane(groundSize, groundSize, 10, 10);
    for (int i = 0; i < mesh.vertexCount*2; i++)
        mesh.texcoords[i] *= groundSize/tileSize;
    UpdateMeshBuffer(mesh, 1, mesh.texcoords,
                     mesh.vertexCount*2*sizeof(float), 0);

    Model ground = LoadModelFromMesh(mesh);
    ground.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = grass;

    Player player = {};
    player.feet = Vector3{ 0.0f, 0.0f, 6.0f };
    player.onGround = true;

    // мультиплеер: сеть через purr (см. multiplayer.h / purr_bridge.c)
    static Multiplayer mp = {};
    Texture2D playerTex = FileExists("player.png") ? LoadTexture("player.png") : Texture2D{};

    static Editor editor = {};
    loading();
    LoadMaterials(&editor);
    loading();
    LoadLevel(&editor);
    bool building = false, third = false, smooth = false;

    static Lights lights = {};
    loading();
    LoadLights(&lights);
    ground.materials[0].shader = lights.lit;

    static Stats stats;
    static Inventory inv;
    loading();
    LoadInventory(&inv);
    inv.font = SchemeFontAt(uiFontName, 32);
    static Particles particles;
    loading();
    LoadParticles(&particles);
    // тестовые предметы на полу
    SpawnDrop(&inv, ITEM_SHOTGUN, 1, Vector3{ 0.0f, 1.5f, 4.0f }, Vector3{});
    SpawnDrop(&inv, ITEM_STONE, 5, Vector3{ -1.0f, 1.5f, 3.5f }, Vector3{});
    SpawnDrop(&inv, ITEM_APPLE, 3, Vector3{  0.0f, 2.0f, 3.0f }, Vector3{});
    SpawnDrop(&inv, ITEM_STICK, 1, Vector3{  1.0f, 2.5f, 3.5f }, Vector3{});

    static Console con;
    static Effects effects = {};
    LoadEffects(&effects);
    Vector3 airWish = {};       // направление прыжка, пока ввод заблокирован
    static Rag rags[MP_MAX_PLAYERS];
    Log(&con, "help - command list");

    auto toggleBuild = [&]()
    {
        if (!building && me.down) { Log(&con, "Can't build while down"); return; }
        building = !building;
        if (building)
        {
            editor.cam = cam;
            editor.drag = -1;
            EnableCursor();
            return;
        }
        SaveMap(&editor, &lights, &particles);
        DisableCursor();
        while (TouchesAny(player.feet, editor.blocks, editor.count))
            player.feet.y += 0.5f;
        Vector3 eye = Vector3Add(player.feet, Vector3{ 0, EYE_HEIGHT, 0 });
        cam.target = Vector3Add(cam.target, Vector3Subtract(eye, cam.position));
        cam.position = eye;
    };

    auto toggleSmooth = [&]()
    {
        smooth = !smooth;
        auto filter = [&](Texture2D t)
        {
            if (t.id) SetTextureFilter(t, !smooth ? TEXTURE_FILTER_POINT :
                      t.mipmaps > 1 ? TEXTURE_FILTER_TRILINEAR : TEXTURE_FILTER_BILINEAR);
        };
        filter(grass);
        filter(playerTex);
        for (int i = 0; i < editor.matCount; i++) filter(editor.mats[i]);
        int v = smooth;
        SetShaderValue(lights.lit, GetShaderLocation(lights.lit, "smoothMode"), &v, SHADER_UNIFORM_INT);
    };

    auto run = [&](const std::string &text)
    {
        char cmd[32] = {}, a[64] = {};
        float x = 0, y = 0, z = 0;
        sscanf(text.c_str(), "%31s %63s", cmd, a);
        auto is = [&](const char *s) { return strcmp(cmd, s) == 0; };
        if (is("help"))
        {
            Log(&con, "build_mode  ragdoll  third  shader  pos  fps  clear");
            Log(&con, "item ID [count]  items  heal  hp N  tp x y z");
            Log(&con, "connect [ip|code]  host  room  disconnect");
            Log(&con, "map NAME  maps  font NAME  fonts");
            Log(&con, "effect NAME SECONDS  effect clear");
        }
        else if (is("maps"))
        {
            Log(&con, "main");
            if (DirectoryExists("maps"))
                for (const auto &d : std::filesystem::directory_iterator("maps"))
                    if (d.is_directory()) Log(&con, "%s", d.path().filename().string().c_str());
        }
        else if (is("map"))
        {
            std::string name = a;
            if (name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
            { Log(&con, "Usage: map name (a-z 0-9 _ -)"); return; }
            SaveMap(&editor, &lights, &particles);
            double start = GetTime();
            LoadingFrame(0);
            curMap = name;
            LoadMap(&editor, &lights, &particles);
            while (GetTime() - start < 0.5) LoadingFrame((int)(GetTime()*8));
            memset(inv.drops, 0, sizeof inv.drops);
            memset(rags, 0, sizeof rags);
            me = Down{};
            player.feet = Vector3{ 0, 0, 6 };
            player.velY = 0;
            while (TouchesAny(player.feet, editor.blocks, editor.count)) player.feet.y += 0.5f;
            Log(&con, "Map: %s%s", a, mp.mode == MP_OFFLINE ? "" : " (local only)");
        }
        else if (is("fonts"))
        {
            std::string row;
            for (const SchemeDef &d : schemeDefs)
            {
                row += d.name + "  ";
                if (row.size() > 60) { Log(&con, "%s", row.c_str()); row.clear(); }
            }
            Log(&con, "%s", schemeDefs.empty() ? "ClientScheme.res not found" : row.c_str());
        }
        else if (is("font") && a[0])
        {
            uiFontName = FindDef(a).name;
            inv.font = SchemeFontAt(uiFontName, 32);
            Log(&con, "Font: %s", uiFontName.c_str());
        }
        else if (is("build_mode")) toggleBuild();
        else if (is("effect"))
        {
            float sec = 10;
            sscanf(text.c_str(), "%*s %*s %f", &sec);
            int id = FindEffect(a);
            if (strcmp(a, "clear") == 0) memset(effects.left, 0, sizeof effects.left);
            else if (id < 0) Log(&con, "Usage: effect blind|drunk seconds");
            else
            {
                effects.left[id] = Clamp(sec, 0, 3600);
                Log(&con, "Effect %s: %d s", a, (int)effects.left[id]);
            }
        }
        else if (is("ragdoll"))
        {
            if (building) Log(&con, "Leave build mode first");
            else if (me.down) StandUp(&player, editor.blocks, editor.count);
            else
            {
                GoDown(&player, true);
                Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
                Knock(Vector3{ f.x*4, 0, f.z*4 });
                if (inv.open) { inv.open = false; DisableCursor(); }
            }
        }
        else if (is("third")) third = !third;
        else if (is("shader")) { toggleSmooth(); Log(&con, smooth ? "Smooth graphics" : "Retro graphics"); }
        else if (is("items"))
            for (int i = 1; i < ITEM_COUNT; i++) Log(&con, "%d - %s", i, ItemDefaults(i).name);
        else if (is("item"))
        {
            int id = 0, n = 1;
            if (sscanf(text.c_str(), "%*s %d %d", &id, &n) < 1 || id < 1 || id >= ITEM_COUNT)
            { Log(&con, "Usage: item ID [count], list: items"); return; }
            n = (int)Clamp((float)n, 1, (float)ItemDefaults(id).maxStack);
            Ray ray = building ? GetScreenToWorldRay(GetMousePosition(), editor.cam)
                               : Ray{ cam.position, Vector3Normalize(Vector3Subtract(cam.target, cam.position)) };
            float d = fminf(RayWorld(ray, editor.blocks, editor.count), 20.0f);
            Vector3 pos = Vector3Add(ray.position, Vector3Scale(ray.direction, fmaxf(d - 0.4f, 0.0f)));
            pos.y += 0.3f;
            if (!SpawnDrop(&inv, id, n, pos, Vector3{})) { Log(&con, "Too many items"); return; }
            if (mp.mode == MP_CLIENT)       // предметами владеет хост
            {
                inv.netThrow = true; inv.netThrowId = id; inv.netThrowCount = n;
                inv.netThrowPos = pos; inv.netThrowVel = Vector3{};
                MpLocalThrow(&mp, &inv);
            }
            Log(&con, "Spawned: %s x%d", ItemDefaults(id).name, n);
        }
        else if (is("heal"))
        {
            stats.hp = stats.maxHp;
            if (me.down) StandUp(&player, editor.blocks, editor.count);
            Log(&con, "Healed");
        }
        else if (is("hp") && a[0])
        {
            stats.hp = Clamp((float)atof(a), 0, stats.maxHp);
            if (stats.hp <= 0 && !me.down) GoDown(&player, false);
            Log(&con, "hp = %d", (int)stats.hp);
        }
        else if (is("tp") && sscanf(text.c_str(), "%*s %f %f %f", &x, &y, &z) == 3)
        {
            player.feet = MpClampPos(x, fmaxf(y, 0.0f), z);
            player.velY = 0;
        }
        else if (is("pos")) Log(&con, "%.2f %.2f %.2f", player.feet.x, player.feet.y, player.feet.z);
        else if (is("fps")) Log(&con, "FPS: %d, blocks: %d", GetFPS(), editor.count);
        else if (is("clear")) con.log.clear();
        else if (is("connect"))
        {
            if (a[0]) { MpJoin(&mp, a); Log(&con, "%s", mp.status); }
            else
            {
                if (building) toggleBuild();
                con.open = false;
                mp.menuOpen = true;
                EnableCursor();
            }
        }
        else if (is("host")) { MpHost(&mp, false, MP_DEFAULT_PORT); Log(&con, "%s", mp.status); }
        else if (is("room")) { MpHost(&mp, true, 0); Log(&con, "%s", mp.status); }
        else if (is("disconnect")) { MpStop(&mp, "Disconnected"); Log(&con, "%s", mp.status); }
        else Log(&con, "Unknown command, see help");
    };

    while (!WindowShouldClose())
    {
        // полноэкранный режим по F11 (или Alt+Enter)
        if (IsKeyPressed(KEY_F11) ||
            (IsKeyDown(KEY_LEFT_ALT) && IsKeyPressed(KEY_ENTER)))
            ToggleFullscreen();

        if (!con.open) UpdateMultiplayerUI(&mp, false);
        std::string command;
        if (UpdateConsole(&con, &command, !mp.menuOpen)) run(command);
        SetExitKey(con.open ? KEY_NULL : KEY_ESCAPE);
        bool typing = con.open || mp.menuOpen;

        if (!typing && IsKeyPressed(KEY_F5)) third = !third;

        int self = mp.mode == MP_OFFLINE ? 0 : mp.myId;

        if (building)
        {
            if (!typing)
            {
                UpdateLamps(&lights, &editor);
                UpdateEmitters(&particles, &editor, &lights);
                UpdateEditor(&editor);
            }
        }
        else
        {
            Vector2 mouse = {};
            bool moving = false;
            Vector3 wish = {};

            if (!inv.open && !typing)
            {
                mouse = GetMouseDelta();
                moving = IsKeyDown(KEY_W) || IsKeyDown(KEY_A) ||
                         IsKeyDown(KEY_S) || IsKeyDown(KEY_D);

                Vector3 before = cam.position;
                UpdateCamera(&cam, CAMERA_FIRST_PERSON);
                cam.up = Vector3{ 0.0f, 1.0f, 0.0f };   // иначе Q/E наклоняют камеру
                // у UpdateCamera своя скорость и не нормализованная диагональ,
                // поэтому берём у неё только направление, а скорость задаёт UpdatePlayer
                Vector3 delta = Vector3Subtract(cam.position, before);
                wish = Vector3Normalize(Vector3{ delta.x, 0.0f, delta.z });
            }

            // открытый инвентарь или консоль не обрывают прыжок
            if ((inv.open || typing) && !player.onGround) wish = airWish;
            airWish = wish;
            if (effects.left[FX_DRUNK] > 0)     // пьяного заносит
                wish = Turn(wish, sinf((float)GetTime()*1.7f)*30.0f);

            if (me.down)
            {
                me.carriedBy = 0;
                if (mp.mode != MP_OFFLINE && me.noCarry <= 0)
                    for (int id = 1; id < MP_MAX_PLAYERS && !me.carriedBy; id++)
                        if (id != self && mp.players[id].active && !mp.players[id].down &&
                            mp.players[id].carry == self) me.carriedBy = id;
                const MpPlayer *c = &mp.players[me.carriedBy];
                UpdateDowned(&player, &stats, editor.blocks, editor.count,
                             me.carriedBy != 0, c->render, c->yaw);
            }
            else
            {
                if (typing) player.onGround = false;    // пробел в консоли не прыгает
                UpdatePlayer(&player, wish, editor.blocks, editor.count);
            }

            Vector3 eye = Vector3Add(player.feet, Vector3{ 0.0f, me.down ? 0.5f : EYE_HEIGHT, 0.0f });
            cam.target = Vector3Add(cam.target, Vector3Subtract(eye, cam.position));
            cam.position = eye;
            Vector3 look = Vector3Normalize(Vector3Subtract(cam.target, cam.position));

            if (me.carrying && (mp.mode == MP_OFFLINE || !mp.players[me.carrying].active ||
                                !mp.players[me.carrying].down)) me.carrying = 0;

            if (!typing && !me.down)
            {
                if (!inv.open && IsKeyPressed(KEY_E) && mp.mode != MP_OFFLINE)
                {
                    if (me.carrying) me.carrying = 0;
                    else for (int id = 1; id < MP_MAX_PLAYERS; id++)
                    {
                        const MpPlayer *p = &mp.players[id];
                        if (id == self || !p->active || !p->down) continue;
                        Vector3 to = Vector3Subtract(p->pos, player.feet);
                        if (Vector3Length(to) > 2.5f) continue;
                        to.y = 0;
                        if (Vector3DotProduct(Vector3Normalize(to), look) > 0.3f) { me.carrying = id; break; }
                    }
                }

                ShotResult shot = {};
                if (me.carrying)        // руки заняты: ЛКМ швыряет тело
                {
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
                    {
                        MpThrowBody(&mp, me.carrying, Vector3Add(Vector3Scale(look, 12.0f), Vector3{ 0, 4, 0 }));
                        me.carrying = 0;
                    }
                }
                else
                {
                    // другие игроки как цели для дроби (friendly fire)
                    ShotTarget targets[MP_MAX_PLAYERS];
                    int targetCount = MpCollectTargets(&mp, targets, MP_MAX_PLAYERS);
                    UpdateOffHand(&inv);
                    UpdateInventory(&inv, &player, &stats, look, editor.blocks, editor.count,
                                    targets, targetCount, &shot);
                }
                if (shot.fired) MpLocalShotFired(&mp, &shot);
                if (inv.netThrow) MpLocalThrow(&mp, &inv);
                bool holding = !me.carrying && ViewTexture(&inv).id != 0;
                UpdateGun(&inv.gun, &player, holding, editor.blocks, editor.count);
            }
            else if (!me.down)      // отдача тоже не замирает от консоли
            {
                float dt = fminf(GetFrameTime(), 0.05f);
                MoveHorizontal(&player, inv.gun.push.x*dt, inv.gun.push.z*dt, editor.blocks, editor.count);
                inv.gun.push = Vector3Scale(inv.gun.push, expf((player.onGround ? -10.0f : -1.5f)*dt));
            }
            if (!me.down) UpdateStats(&stats, GetFrameTime());
            // у подключённого клиента предметы на земле ведёт хост (снапшоты + запросы подбора)
            if (!(mp.mode == MP_CLIENT && mp.connected))
            {
                Player picker = player;
                if (me.down) picker.feet.y = -100;      // полутруп не подбирает
                UpdateDrops(&inv, &picker, editor.blocks, editor.count);
            }

            UpdateHands(&hands, moving && player.onGround, mouse);
        }

        Vector3 netLook = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        UpdateMultiplayer(&mp, &player, &stats, &inv, atan2f(netLook.x, netLook.z)*RAD2DEG);
        self = mp.mode == MP_OFFLINE ? 0 : mp.myId;

        Camera3D view = building ? editor.cam : cam;
        UpdateEffects(&effects);
        bool blind = !building && effects.left[FX_BLIND] > 0;
        bool drunk = !building && effects.left[FX_DRUNK] > 0;
        if (!building && third && !blind)       // слепой видит только от первого лица
        {
            Ray back = { cam.position, Vector3Negate(netLook) };
            float d = Clamp(RayWorld(back, editor.blocks, editor.count) - 0.2f, 0.3f, 3.0f);
            view.position = Vector3Add(cam.position, Vector3Scale(back.direction, d));
            view.target = Vector3Add(view.position, netLook);
        }
        if (drunk)          // голова кружится
        {
            float t = (float)GetTime();
            view.target.x += sinf(t*1.3f)*0.08f;
            view.target.y += sinf(t*2.1f)*0.06f;
            view.target.z += cosf(t*1.1f)*0.08f;
            view.up = Vector3RotateByAxisAngle(view.up, netLook, sinf(t*0.9f)*0.18f);
        }
        ApplyLights(&lights, view.position);

        for (int id = 0; id < MP_MAX_PLAYERS; id++)
        {
            bool mine = id == self;
            const MpPlayer *p = &mp.players[id];
            bool down = mine ? me.down : (mp.mode != MP_OFFLINE && id > 0 && p->active && p->down);
            if (!down) { rags[id].live = false; continue; }
            bool carried = mine && me.carriedBy;
            if (!mine)
                for (int c = 1; c < MP_MAX_PLAYERS; c++)
                    if (c != id && ((c == self && me.carrying == id) ||
                                    (mp.players[c].active && mp.players[c].carry == id))) carried = true;
            UpdateRag(&rags[id], mine ? player.feet : p->render, mine ? stats.hp : p->hp,
                      carried, editor.blocks, editor.count);
        }

        auto drawOverlay = [&]()
        {
            if (building || (third && !blind) || me.down || me.carrying) return;
            Color tint = { 140, 130, 210, 255 };
            Texture2D gunTex = ViewTexture(&inv);
            Texture2D offTex = OffTexture(&inv);
            if (gunTex.id != 0)     // оружие вместо правой руки
            {
                if (offTex.id != 0) DrawArm(&hands, -1.0f, tint, offTex);
                DrawGunView(&inv.gun, &hands, gunTex, tint);
                DrawCircle(gameW/2, gameH/2, 1.5f, RAYWHITE);
            }
            else
            {
                DrawArm(&hands, -1.0f, tint, offTex);
                DrawArm(&hands,  1.0f, tint, HeldTexture(&inv));
            }
        };

        if (smooth)
        {
            int k = GetScreenWidth() <= 1920 ? 2 : 1;     // сглаживание суперсэмплингом
            int w = GetScreenWidth()*k, h = GetScreenHeight()*k;
            if (hiRT.texture.width != w || hiRT.texture.height != h)
            {
                if (hiRT.id) UnloadRenderTexture(hiRT);
                hiRT = LoadRenderTexture(w, h);
                SetTextureFilter(hiRT.texture, TEXTURE_FILTER_BILINEAR);
            }
        }

        UpdateGifs(); BeginTextureMode(smooth ? hiRT : rt);
            ClearBackground(Color{ 15, 12, 50, 255 });
            BeginMode3D(view);
                DrawModel(ground, Vector3{ 0, 0, 0 }, 1.0f, WHITE);
                BeginShaderMode(lights.lit);
                for (int i = 0; i < editor.count; i++)
                    DrawBlock(&editor.blocks[i], editor.mats[editor.blocks[i].mat], WHITE);
                EndShaderMode();
                DrawDrops(&inv, view);
                BeginShaderMode(inv.cutout);
                DrawNetPlayers(&mp, view, &inv, playerTex);
                for (int id = 0; id < MP_MAX_PLAYERS; id++)
                    if (rags[id].live && (id != self || (third && !blind) || building)) DrawRag(&rags[id], playerTex);
                if (third && !blind && !building && !me.down && playerTex.id)
                    DrawBillboard(view, playerTex, Vector3Add(player.feet, Vector3{ 0, 0.9f, 0 }),
                                  1.8f, Color{ 235, 230, 255, 255 });
                EndShaderMode();
                DrawNetShots(&mp);
                DrawHits(&inv.gun);
                DrawLamps(&lights, view, building);
                DrawEmitters(&particles, view, building);
                if (building) DrawEditorGizmo(&editor);
                if (blind) DrawBlindFog(cam.position);
            EndMode3D();
            if (!smooth) drawOverlay();
        EndTextureMode();

        if (smooth)
        {
            BeginTextureMode(handRT);
                ClearBackground(BLANK);
                drawOverlay();
            EndTextureMode();
        }

        BeginDrawing();
            ClearBackground(BLACK);
            Rectangle screen = { 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() };
            Rectangle low = { 0, 0, (float)gameW, -(float)gameH };
            if (smooth)
            {
                Rectangle hi = { 0, 0, (float)hiRT.texture.width, -(float)hiRT.texture.height };
                DrawTexturePro(hiRT.texture, hi, screen, Vector2{}, 0, WHITE);
                DrawTexturePro(handRT.texture, low, screen, Vector2{}, 0, WHITE);
            }
            else
            {
                BeginShaderMode(dither);
                    DrawTexturePro(rt.texture, low, screen, Vector2{}, 0, WHITE);
                EndShaderMode();
            }
            if (drunk)      // двоение в глазах
            {
                float t = (float)GetTime();
                Rectangle ghost = { sinf(t*2.3f)*24, cosf(t*1.9f)*14, screen.width, screen.height };
                Texture2D tex = smooth ? hiRT.texture : rt.texture;
                Rectangle src = { 0, 0, (float)tex.width, -(float)tex.height };
                DrawTexturePro(tex, src, ghost, Vector2{}, 0, Fade(WHITE, 0.4f));
            }
            if (building)
            {
                DrawBuildUI(&editor, &particles);
            }
            else
            {
                if (me.down) DrawRectangleRec(screen, Fade(RED, 0.3f));
                // HUD масштабируется тем же UiScale (от монитора), что и остальной интерфейс
                float ui = UiScale();
                float y = (float)GetScreenHeight() - 30.0f*ui;
                float bx = 20.0f*ui, bw = 160.0f*ui, bh = 4.0f*ui;
                DrawRectangle((int)bx, (int)(y - 8.0f*ui), (int)bw, (int)bh, Fade(BLACK, 0.6f));
                DrawRectangle((int)bx, (int)(y - 8.0f*ui),
                              (int)(bw*Clamp(stats.hp/stats.maxHp, 0.0f, 1.0f)), (int)bh, ORANGE);
                const char *hpText = TextFormat("%d/%d", (int)stats.hp, (int)stats.maxHp);
                float hpW = SWidth(hpText);
                SText(hpText, bx, y, RAYWHITE);
                if (!me.carriedBy) SText(TextFormat("+%g", stats.regen), bx + hpW + 10*ui, y, GREEN);
                if (ViewTexture(&inv).id != 0)
                {
                    const char *ammo = inv.gun.reload > 0 ? "RELOAD" : TextFormat("%d/%d", inv.gun.ammo, SG_AMMO);
                    SText(ammo, GetScreenWidth() - 20.0f*ui - SWidth(ammo), y, RAYWHITE);
                }
                if (me.carrying)
                    SText("E - drop, LMB - throw", (GetScreenWidth() - SWidth("E - drop, LMB - throw"))/2,
                          GetScreenHeight()*0.8f, RAYWHITE);
                DrawInventory(&inv);
                DrawOffHand(&inv);
                if (!blind) DrawNetPlayerTags(&mp, view, inv.font);
                DrawEffectIcons(&effects);
                DrawMultiplayerHud(&mp, inv.font);
            }
            DrawConsole(&con);
            DrawMultiplayerMenu(&mp, inv.font);
        EndDrawing();
    }

    purr_mp_close();
    if (playerTex.id != 0) UnloadTexture(playerTex);
    SaveMap(&editor, &lights, &particles);
    UnloadParticles(&particles);
    inv.font = GetFontDefault();      // шрифты схемы выгружаются отдельно
    UnloadScheme();
    UnloadInventory(&inv);
    UnloadLights(&lights);
    UnloadEditor(&editor);
    UnloadModel(ground);
    UnloadTexture(grass);
    UnloadHands(&hands);
    UnloadShader(dither);
    UnloadRenderTexture(rt);
    UnloadRenderTexture(handRT);
    if (hiRT.id) UnloadRenderTexture(hiRT);
    CloseWindow();
    return 0;
}