#include "raylib.h"
#include "ui.h"
#include "hands.h"
#include "player.h"
#include "editor.h"
#include "lights.h"
#include "inventory.h"
#include "offhand.h"
#include "particles.h"
#include "multiplayer.h"

int main()
{
    const int gameW = 640, gameH = 360;

    // вертикальная синхронизация вместо жёсткого лимита кадров
    SetConfigFlags(FLAG_VSYNC_HINT);
    InitWindow(1280, 720, "retro");
    DisableCursor();

    RenderTexture2D rt = LoadRenderTexture(gameW, gameH);
    SetTextureFilter(rt.texture, TEXTURE_FILTER_POINT);
    Shader dither = LoadShader(nullptr, "dither.fs");
    Hands hands = LoadHands();

    Camera3D cam = {};
    cam.position = Vector3{ 0.0f, EYE_HEIGHT, 6.0f };
    cam.target = Vector3{ 0.0f, EYE_HEIGHT, 0.0f };
    cam.up = Vector3{ 0.0f, 1.0f, 0.0f };
    cam.fovy = 75.0f;
    cam.projection = CAMERA_PERSPECTIVE;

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
    LoadMaterials(&editor);
    LoadLevel(&editor);
    bool building = false;

    static Lights lights = {};
    LoadLights(&lights);
    ground.materials[0].shader = lights.lit;

    static Stats stats;
    static Inventory inv;
    LoadInventory(&inv);
    static Particles particles;
    LoadParticles(&particles);
    // тестовые предметы на полу
    SpawnDrop(&inv, ITEM_SHOTGUN, 1, Vector3{ 0.0f, 1.5f, 4.0f }, Vector3{});
    SpawnDrop(&inv, ITEM_STONE, 5, Vector3{ -1.0f, 1.5f, 3.5f }, Vector3{});
    SpawnDrop(&inv, ITEM_APPLE, 3, Vector3{  0.0f, 2.0f, 3.0f }, Vector3{});
    SpawnDrop(&inv, ITEM_STICK, 1, Vector3{  1.0f, 2.5f, 3.5f }, Vector3{});

    while (!WindowShouldClose())
    {
        // полноэкранный режим по F11 (или Alt+Enter)
        if (IsKeyPressed(KEY_F11) ||
            (IsKeyDown(KEY_LEFT_ALT) && IsKeyPressed(KEY_ENTER)))
            ToggleFullscreen();

        UpdateMultiplayerUI(&mp, !building);

        if (IsKeyPressed(KEY_TAB) && !inv.open && !mp.menuOpen)
        {
            building = !building;
            if (building)
            {
                editor.cam = cam;
                editor.drag = -1;
                EnableCursor();
            }
            else
            {
                SaveLevel(&editor);
                SaveLamps(&lights);
                SaveParticles(&particles);
                DisableCursor();
                while (TouchesAny(player.feet, editor.blocks, editor.count))
                    player.feet.y += 0.5f;
                cam.target = Vector3Add(cam.target, Vector3Subtract(
                    Vector3Add(player.feet, Vector3{ 0, EYE_HEIGHT, 0 }), cam.position));
                cam.position = Vector3Add(player.feet, Vector3{ 0, EYE_HEIGHT, 0 });
            }
        }

        if (building)
        {
            UpdateLamps(&lights, &editor);
            UpdateEmitters(&particles, &editor, &lights);
            UpdateEditor(&editor);
        }
        else
        {
            Vector2 mouse = {};
            bool moving = false;
            Vector3 wish = {};

            if (!inv.open && !mp.menuOpen)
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
            UpdatePlayer(&player, wish, editor.blocks, editor.count);

            Vector3 eye = Vector3Add(player.feet, Vector3{ 0.0f, EYE_HEIGHT, 0.0f });
            cam.target = Vector3Add(cam.target, Vector3Subtract(eye, cam.position));
            cam.position = eye;

            Vector3 look = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
            if (!mp.menuOpen)       // клики по меню сети не должны стрелять/использовать предметы
            {
                // другие игроки как цели для дроби (friendly fire)
                ShotTarget targets[MP_MAX_PLAYERS];
                int targetCount = MpCollectTargets(&mp, targets, MP_MAX_PLAYERS);
                ShotResult shot = {};
                UpdateOffHand(&inv);
                UpdateInventory(&inv, &player, &stats, look, editor.blocks, editor.count,
                                targets, targetCount, &shot);
                if (shot.fired) MpLocalShotFired(&mp, &shot);
                if (inv.netThrow) MpLocalThrow(&mp, &inv);
                bool holding = ViewTexture(&inv).id != 0;
                UpdateGun(&inv.gun, &player, holding, editor.blocks, editor.count);
            }
            UpdateStats(&stats, GetFrameTime());
            // у подключённого клиента предметы на земле ведёт хост (снапшоты + запросы подбора)
            if (!(mp.mode == MP_CLIENT && mp.connected))
                UpdateDrops(&inv, &player, editor.blocks, editor.count);

            UpdateHands(&hands, moving && player.onGround, mouse);
        }

        Camera3D view = building ? editor.cam : cam;
        ApplyLights(&lights, view.position);

        Vector3 netLook = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        UpdateMultiplayer(&mp, &player, &stats, &inv, atan2f(netLook.x, netLook.z)*RAD2DEG);

        UpdateGifs(); BeginTextureMode(rt);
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
                EndShaderMode();
                DrawNetShots(&mp);
                DrawHits(&inv.gun);
                DrawLamps(&lights, view, building);
                DrawEmitters(&particles, view, building);
                if (building) DrawEditorGizmo(&editor);
            EndMode3D();
            if (!building)
            {
                Color tint = { 140, 130, 210, 255 };
                Texture2D gunTex = ViewTexture(&inv);
                Texture2D offTex = OffTexture(&inv);
                if (gunTex.id != 0)     // оружие вместо правой руки
                {
                    if (offTex.id != 0) DrawArm(&hands, -1.0f, tint, offTex);
                    DrawGunView(&inv.gun, &hands, gunTex, tint);
                    GunSmoke(&particles, inv.gun.muzzle, inv.gun.smoke > 0);
                    DrawCircle(gameW/2, gameH/2, 1.5f, RAYWHITE);
                }
                else
                {
                    DrawArm(&hands, -1.0f, tint, offTex);
                    DrawArm(&hands,  1.0f, tint, HeldTexture(&inv));
                }
            }
        EndTextureMode();

        BeginDrawing();
            ClearBackground(BLACK);
            BeginShaderMode(dither);
                DrawTexturePro(rt.texture,
                    Rectangle{ 0, 0, (float)gameW, -(float)gameH },
                    Rectangle{ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
                    Vector2{ 0, 0 }, 0.0f, WHITE);
            EndShaderMode();
            if (building)
            {
                DrawEditorUI(&editor);
                DrawEmitterUI(&particles, inv.font);
            }
            else
            {
                // HUD масштабируется тем же UiScale (от монитора), что и остальной интерфейс
                float ui = UiScale();
                float hudFs = 30.0f*ui;
                float y = (float)GetScreenHeight() - 40.0f*ui;
                float bx = 20.0f*ui, bw = 200.0f*ui, bh = 4.0f*ui;
                DrawRectangle((int)bx, (int)(y - 6.0f*ui), (int)bw, (int)bh, Fade(BLACK, 0.6f));
                DrawRectangle((int)bx, (int)(y - 6.0f*ui),
                              (int)(bw*Clamp(stats.hp/stats.maxHp, 0.0f, 1.0f)), (int)bh, ORANGE);
                const char *hpText = TextFormat("%d/%d", (int)stats.hp, (int)stats.maxHp);
                DrawTextEx(inv.font, hpText, Vector2{ bx, y }, hudFs, 1, RAYWHITE);
                float hpW = MeasureTextEx(inv.font, hpText, hudFs, 1).x;
                DrawTextEx(inv.font, TextFormat("+%g", stats.regen),
                           Vector2{ bx + hpW + 14.0f*ui, y }, hudFs, 1, GREEN);
                if (ViewTexture(&inv).id != 0)
                {
                    const char *ammo = inv.gun.reload > 0 ? "RELOAD" : TextFormat("%d/%d", inv.gun.ammo, SG_AMMO);
                    float aw = MeasureTextEx(inv.font, ammo, hudFs, 1).x;
                    DrawTextEx(inv.font, ammo, Vector2{ GetScreenWidth() - 20.0f*ui - aw, y }, hudFs, 1, RAYWHITE);
                }
                DrawInventory(&inv);
                DrawOffHand(&inv);
                DrawNetPlayerTags(&mp, view, inv.font);
                DrawMultiplayerHud(&mp, inv.font);
            }
            DrawMultiplayerMenu(&mp, inv.font);
        EndDrawing();
    }

    purr_mp_close();
    if (playerTex.id != 0) UnloadTexture(playerTex);
    SaveLevel(&editor);
    SaveLamps(&lights);
    SaveParticles(&particles);
    UnloadParticles(&particles);
    UnloadInventory(&inv);
    UnloadLights(&lights);
    UnloadEditor(&editor);
    UnloadModel(ground);
    UnloadTexture(grass);
    UnloadHands(&hands);
    UnloadShader(dither);
    UnloadRenderTexture(rt);
    CloseWindow();
    return 0;
}