#include "raylib.h"
#include "hands.h"
#include "player.h"

int main()
{
    const int gameW = 640, gameH = 360;

    InitWindow(1280, 720, "retro");
    SetTargetFPS(60);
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

    // пол с повторяющейся травой
    Texture2D grass = LoadTexture("grass_tile.png");
    GenTextureMipmaps(&grass);                  // меньше ряби вдали
    SetTextureFilter(grass, TEXTURE_FILTER_POINT);
    SetTextureWrap(grass, TEXTURE_WRAP_REPEAT);

    const float groundSize = 40.0f;
    const float tileSize = 2.0f;                // размер одной плитки в мире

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

    // препятствия: { min, max }
    const BoundingBox boxes[] = {
        { { -1.0f, 0.0f, -1.0f }, { 1.0f, 2.0f, 1.0f } },   // высокий куб
        { {  2.0f, 0.0f, -1.0f }, { 4.0f, 1.0f, 1.0f } },   // на него можно запрыгнуть
    };
    const int boxCount = sizeof(boxes)/sizeof(boxes[0]);

    while (!WindowShouldClose())
    {
        Vector2 mouse = GetMouseDelta();
        bool moving = IsKeyDown(KEY_W) || IsKeyDown(KEY_A) ||
                      IsKeyDown(KEY_S) || IsKeyDown(KEY_D);

        // камера считает поворот и желаемое смещение, физика его проверяет
        Vector3 before = cam.position;
        UpdateCamera(&cam, CAMERA_FIRST_PERSON);
        UpdatePlayer(&player, Vector3Subtract(cam.position, before), boxes, boxCount);

        Vector3 eye = Vector3Add(player.feet, Vector3{ 0.0f, EYE_HEIGHT, 0.0f });
        cam.target = Vector3Add(cam.target, Vector3Subtract(eye, cam.position));
        cam.position = eye;

        UpdateHands(&hands, moving && player.onGround, mouse);

        BeginTextureMode(rt);
            ClearBackground(Color{ 15, 12, 50, 255 });
            BeginMode3D(cam);
                DrawModel(ground, Vector3{ 0, 0, 0 }, 1.0f, Color{ 120, 120, 200, 255 });
                for (int i = 0; i < boxCount; i++)
                {
                    Vector3 size = Vector3Subtract(boxes[i].max, boxes[i].min);
                    Vector3 center = Vector3Add(boxes[i].min, Vector3Scale(size, 0.5f));
                    DrawCubeV(center, size, PURPLE);
                    DrawCubeWiresV(center, size, BLACK);
                }
            EndMode3D();
            DrawArms(&hands, Color{ 140, 130, 210, 255 });
        EndTextureMode();

        BeginDrawing();
            ClearBackground(BLACK);
            BeginShaderMode(dither);
                DrawTexturePro(rt.texture,
                    Rectangle{ 0, 0, (float)gameW, -(float)gameH },
                    Rectangle{ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
                    Vector2{ 0, 0 }, 0.0f, WHITE);
            EndShaderMode();
            DrawText("69/100", 20, GetScreenHeight() - 40, 30, RAYWHITE);
        EndDrawing();
    }

    UnloadModel(ground);
    UnloadTexture(grass);
    UnloadHands(&hands);
    UnloadShader(dither);
    UnloadRenderTexture(rt);
    CloseWindow();
    return 0;
}