#include "raylib.h"
#include "hands.h"
#include "player.h"
#include "editor.h"
#include "lights.h"
#include "inventory.h"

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

    static Editor editor = {};
    LoadMaterials(&editor);
    LoadLevel(&editor);
    bool building = false;

    static Lights lights = {};
    LoadLights(&lights);
    ground.materials[0].shader = lights.lit;

    static Inventory inv = {};
    LoadInventory(&inv);
    // тестовые предметы на полу
    SpawnDrop(&inv, ITEM_STONE, 5, Vector3{ -1.0f, 1.5f, 3.5f }, Vector3{});
    SpawnDrop(&inv, ITEM_APPLE, 3, Vector3{  0.0f, 2.0f, 3.0f }, Vector3{});
    SpawnDrop(&inv, ITEM_TEST, 1, Vector3{  1.0f, 2.5f, 3.5f }, Vector3{});

    while (!WindowShouldClose())
    {
        // полноэкранный режим по F11 (или Alt+Enter)
        if (IsKeyPressed(KEY_F11) ||
            (IsKeyDown(KEY_LEFT_ALT) && IsKeyPressed(KEY_ENTER)))
            ToggleFullscreen();

        if (IsKeyPressed(KEY_TAB) && !inv.open)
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
            UpdateEditor(&editor);
        }
        else
        {
            Vector2 mouse = {};
            bool moving = false;
            Vector3 wish = {};

            if (!inv.open)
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
            UpdateInventory(&inv, &player, look);
            UpdateDrops(&inv, &player, editor.blocks, editor.count);

            UpdateHands(&hands, moving && player.onGround, mouse);
        }

        Camera3D view = building ? editor.cam : cam;
        ApplyLights(&lights, view.position);

        BeginTextureMode(rt);
            ClearBackground(Color{ 15, 12, 50, 255 });
            BeginMode3D(view);
                DrawModel(ground, Vector3{ 0, 0, 0 }, 1.0f, WHITE);
                BeginShaderMode(lights.lit);
                for (int i = 0; i < editor.count; i++)
                    DrawBlock(&editor.blocks[i], editor.mats[editor.blocks[i].mat], WHITE);
                EndShaderMode();
                DrawDrops(&inv, view);
                DrawLamps(&lights, view, building);
                if (building) DrawEditorGizmo(&editor);
            EndMode3D();
            if (!building)
                DrawArms(&hands, Color{ 140, 130, 210, 255 }, HeldTexture(&inv));
        EndTextureMode();

        BeginDrawing();
            ClearBackground(BLACK);
            BeginShaderMode(dither);
                DrawTexturePro(rt.texture,
                    Rectangle{ 0, 0, (float)gameW, -(float)gameH },
                    Rectangle{ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
                    Vector2{ 0, 0 }, 0.0f, WHITE);
            EndShaderMode();
            if (building) DrawEditorUI(&editor);
            else
            {
                DrawText("69/100", 20, GetScreenHeight() - 40, 30, RAYWHITE);
                DrawInventory(&inv);
            }
        EndDrawing();
    }

    SaveLevel(&editor);
    SaveLamps(&lights);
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