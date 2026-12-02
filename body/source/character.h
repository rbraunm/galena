#pragma once

#include <d2d1.h>
#include <dwrite.h>

#include "pose.h"

inline constexpr float canvasWidth = 470.0f;
inline constexpr float canvasHeight = 440.0f;
inline constexpr float powerButtonReach = 30.0f;
inline constexpr float knobReach = 26.0f;

struct Lettering {
  IDWriteFactory* factory;
  IDWriteTextFormat* number;
  IDWriteTextFormat* label;
};

void drawCharacter(ID2D1Factory* factory, ID2D1RenderTarget* target, const Lettering& lettering, const Frame& frame, float scale);
D2D1_POINT_2F powerButtonPoint(const Frame& frame, float scale);
D2D1_POINT_2F knobPoint(const Frame& frame, float scale);
bool onUsagePanel(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint);
