#pragma once

#include <d2d1.h>

#include "pose.h"

inline constexpr float canvasWidth = 400.0f;
inline constexpr float canvasHeight = 440.0f;
inline constexpr float powerButtonReach = 30.0f;

void drawCharacter(ID2D1Factory* factory, ID2D1RenderTarget* target, const Frame& frame, float scale);
D2D1_POINT_2F powerButtonPoint(const Frame& frame, float scale);
