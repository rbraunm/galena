#pragma once

#include <d2d1.h>
#include <dwrite.h>

#include "pose.h"

inline constexpr float canvasWidth = 470.0f;
// The canvas leaves room above the head for the bird on it to hover while Galena hops.
inline constexpr float canvasTop = 56.0f;
inline constexpr float canvasHeight = 440.0f + canvasTop;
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
bool onLetter(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint);
bool onUsagePanel(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint);
bool onCodexPet(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint);
bool onVoicePet(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint);
bool onGift(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint, std::size_t gift);
bool onBoostSign(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint);
