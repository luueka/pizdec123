#ifndef UI_H
#define UI_H

#include <math.h>
#include "raylib.h"

// Единый масштаб интерфейса для всей игры.
// Считается от высоты МОНИТОРА, а не окна: на 4K (2160p) UI вдвое крупнее, чем
// на 1080p, и одинаков по размеру в окне и в полноэкранном режиме.
#define UI_BASE_HEIGHT 1080.0f

static float UiScale(void)
{
    int monitor = GetCurrentMonitor();
    int mh = GetMonitorHeight(monitor);
    if (mh <= 0) mh = GetScreenHeight();    // запасной вариант, если монитор не определился
    float s = (float)mh/UI_BASE_HEIGHT;
    if (s < 0.75f) s = 0.75f;
    if (s > 4.0f) s = 4.0f;
    return s;
}

#endif
