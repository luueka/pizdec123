#ifndef BLOCK_H
#define BLOCK_H

#include "raylib.h"
#include "raymath.h"

typedef struct {
    Vector3 center, size;
    float yaw;
    int mat;
    bool stretch;
    float tile;
    int group;
} Block;

static Vector3 Turn(Vector3 v, float deg)
{
    return Vector3RotateByAxisAngle(v, Vector3{ 0, 1, 0 }, deg*DEG2RAD);
}

static Vector3 ToLocal(const Block *b, Vector3 p)
{
    return Turn(Vector3Subtract(p, b->center), -b->yaw);
}

#endif