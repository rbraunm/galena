#include "character.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <dwrite.h>
#include <wrl/client.h>

#include "failure.h"

using Microsoft::WRL::ComPtr;

namespace {

const D2D1_COLOR_F outlineColor = D2D1::ColorF(0x16130f);
const D2D1_COLOR_F shellColor = D2D1::ColorF(0xf1ecdf);
const D2D1_COLOR_F shadeColor = D2D1::ColorF(0xd8d0bd);
const D2D1_COLOR_F shadowColor = D2D1::ColorF(0x000000);
const D2D1_COLOR_F knobInkColor = D2D1::ColorF(0x4a4136);
const D2D1_COLOR_F highlightColor = D2D1::ColorF(0xffffff);
constexpr float pi = 3.14159265f;
constexpr float faceLeft = 46.0f;
constexpr float eyeX = 285.0f;
constexpr float eyeY = 213.0f;
constexpr float knobX = 341.0f;
constexpr float knobY = 206.0f;
constexpr float knobRadius = 15.0f;
constexpr float ledX = 341.0f;
constexpr std::array<float, usageLightCount> ledYs = {121.0f, 158.0f};
const std::array<std::wstring, usageLightCount> ledLabels = {L"Week ", L"Fable "};
constexpr float ledRadius = 2.87f;
constexpr float ledRing = 0.75f;
constexpr float unknownRadius = 3.67f;
constexpr float unknownRing = 1.0f;
constexpr float glowGain = 1.6f;
constexpr float pinGap = 1.3f;
constexpr float pinWidth = 0.7f;
constexpr float pinOpacity = 0.75f;
constexpr D2D1_RECT_F usagePanel = {325.0f, 84.0f, 360.0f, 184.0f};
const D2D1_COLOR_F calmLight = D2D1::ColorF(0x64b9ff);
const D2D1_COLOR_F amberLight = D2D1::ColorF(0xffb61c);
const D2D1_COLOR_F redLight = D2D1::ColorF(0xe8262a);
const D2D1_COLOR_F unlitColor = D2D1::ColorF(0x2e2923);
const D2D1_COLOR_F amberInk = D2D1::ColorF(0xa06200);
const D2D1_COLOR_F redInk = D2D1::ColorF(0xb2261e);
const D2D1_COLOR_F unknownInk = D2D1::ColorF(0xa59c8a);
const D2D1_COLOR_F white = D2D1::ColorF(0xffffff);
const D2D1_COLOR_F black = D2D1::ColorF(0x000000);

D2D1::Matrix3x2F headTransform(const Frame& frame) {
  return D2D1::Matrix3x2F::Rotation(frame.tiltDegrees, D2D1::Point2F(200.0f, 262.0f))
    * D2D1::Matrix3x2F::Translation(0.0f, frame.headDrop);
}

D2D1::Matrix3x2F headPlacement(const Frame& frame, float scale) {
  return headTransform(frame) * D2D1::Matrix3x2F::Translation(0.0f, -frame.hopHeight) * D2D1::Matrix3x2F::Scale(scale, scale);
}

D2D1_POINT_2F onCanvas(const Frame& frame, float scale, D2D1_POINT_2F onHead) {
  return headPlacement(frame, scale).TransformPoint(onHead);
}

D2D1_COLOR_F mixed(const D2D1_COLOR_F& from, const D2D1_COLOR_F& toward, float share) {
  return D2D1::ColorF(from.r + (toward.r - from.r) * share, from.g + (toward.g - from.g) * share,
    from.b + (toward.b - from.b) * share);
}

// The opacity at a distance from the centre of a disc blurred by a Gaussian of the given sigma.
float blurredDisc(float discRadius, float sigma, float distance) {
  constexpr int steps = 32;
  const float step = discRadius / steps;
  const float variance = sigma * sigma;
  float total = 0.0f;
  for (int index = 0; index < steps; ++index) {
    const float along = (static_cast<float>(index) + 0.5f) * step;
    total += along * std::exp(-(distance * distance + along * along) / (2.0f * variance))
      * static_cast<float>(std::cyl_bessel_i(0.0, static_cast<double>(distance * along / variance)));
  }
  return std::min(1.0f, total * step / variance);
}

const D2D1_COLOR_F& lightOf(UsageBand band) {
  switch (band) {
    case UsageBand::amber:
      return amberLight;
    case UsageBand::red:
      return redLight;
    default:
      return calmLight;
  }
}

const D2D1_COLOR_F& inkOf(const UsageLight& usage) {
  if (!usage.percent) {
    return unknownInk;
  }
  switch (usage.band) {
    case UsageBand::amber:
      return amberInk;
    case UsageBand::red:
      return redInk;
    default:
      return outlineColor;
  }
}

struct Leg {
  float hipX;
  float footX;
  float lift;
  bool front;
};

class Painter {
 public:
  Painter(ID2D1Factory* drawingFactory, ID2D1RenderTarget* renderTarget) : factory(drawingFactory), target(renderTarget) {
    check(target->CreateSolidColorBrush(outlineColor, &brush), "create the brush");
    check(target->CreateSolidColorBrush(outlineColor, &accent), "create the accent brush");
    const auto rounded = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
      D2D1_LINE_JOIN_ROUND);
    check(factory->CreateStrokeStyle(rounded, nullptr, 0, &roundStroke), "create the stroke style");
  }

  void ellipse(D2D1_POINT_2F center, float radiusX, float radiusY, const D2D1_COLOR_F& color, float opacity = 1.0f) {
    useColor(color, opacity);
    target->FillEllipse(D2D1::Ellipse(center, radiusX, radiusY), brush.Get());
  }

  void ring(D2D1_POINT_2F center, float radius, const D2D1_COLOR_F& color, float width, float opacity = 1.0f) {
    useColor(color, opacity);
    target->DrawEllipse(D2D1::Ellipse(center, radius, radius), brush.Get(), width);
  }

  void rectangle(float left, float top, float right, float bottom, const D2D1_COLOR_F& color) {
    useColor(color, 1.0f);
    target->FillRectangle(D2D1::RectF(left, top, right, bottom), brush.Get());
  }

  void box(float left, float top, float right, float bottom, float radius, const D2D1_COLOR_F& fill, float outlineWidth) {
    useColor(fill, 1.0f);
    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, top, right, bottom), radius, radius), brush.Get());
    outline(left, top, right, bottom, radius, outlineWidth);
  }

  void pill(const D2D1_RECT_F& area, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& edge, float edgeWidth, float opacity) {
    const float radius = (area.bottom - area.top) / 2.0f;
    useColor(fill, opacity);
    target->FillRoundedRectangle(D2D1::RoundedRect(area, radius, radius), brush.Get());
    useColor(edge, opacity);
    target->DrawRoundedRectangle(D2D1::RoundedRect(area, radius, radius), brush.Get(), edgeWidth);
  }

  void text(const std::wstring& words, const D2D1_RECT_F& area, IDWriteTextFormat* format, const D2D1_COLOR_F& color,
      float opacity) {
    useColor(color, opacity);
    target->DrawTextW(words.c_str(), static_cast<UINT32>(words.size()), format, area, brush.Get());
  }

  void layout(IDWriteTextLayout* words, D2D1_POINT_2F origin, DWRITE_TEXT_RANGE accented, const D2D1_COLOR_F& color,
      const D2D1_COLOR_F& accentColor, float opacity) {
    useColor(color, opacity);
    accent->SetColor(accentColor);
    accent->SetOpacity(opacity);
    check(words->SetDrawingEffect(accent.Get(), accented), "colour the text");
    target->DrawTextLayout(origin, words, brush.Get());
  }

  // A disc of light blurred by a Gaussian, drawn as a radial gradient of the blurred profile.
  void glow(D2D1_POINT_2F center, float discRadius, float sigma, float gain, const D2D1_COLOR_F& color, float opacity) {
    constexpr int stopCount = 24;
    const float reach = discRadius + 3.5f * sigma;
    D2D1_GRADIENT_STOP stops[stopCount];
    for (int index = 0; index < stopCount; ++index) {
      const float position = static_cast<float>(index) / (stopCount - 1);
      const float alpha = std::min(1.0f, blurredDisc(discRadius, sigma, position * reach) * gain);
      stops[index] = D2D1::GradientStop(position, D2D1::ColorF(color.r, color.g, color.b, alpha));
    }
    fillRadial(stops, stopCount, D2D1::RadialGradientBrushProperties(center, D2D1::Point2F(), reach, reach), reach, opacity);
  }

  void shine(D2D1_POINT_2F center, float radius, const D2D1_COLOR_F& middle, const D2D1_COLOR_F& edge, float opacity) {
    D2D1_GRADIENT_STOP stops[] = {D2D1::GradientStop(0.0f, middle), D2D1::GradientStop(1.0f, edge)};
    const auto offset = D2D1::Point2F(-0.12f * radius, -0.12f * radius);
    fillRadial(stops, 2, D2D1::RadialGradientBrushProperties(center, offset, radius, radius), radius, opacity);
  }

  void outline(float left, float top, float right, float bottom, float radius, float width) {
    useColor(outlineColor, 1.0f);
    target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, top, right, bottom), radius, radius), brush.Get(), width,
      roundStroke.Get());
  }

  void line(const std::vector<D2D1_POINT_2F>& points, const D2D1_COLOR_F& color, float width, float opacity = 1.0f) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    check(factory->CreatePathGeometry(&path), "create a path");
    check(path->Open(&sink), "open a path");
    sink->BeginFigure(points.front(), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLines(points.data() + 1, static_cast<UINT32>(points.size() - 1));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    check(sink->Close(), "close a path");
    useColor(color, opacity);
    target->DrawGeometry(path.Get(), brush.Get(), width, roundStroke.Get());
  }

  void curve(D2D1_POINT_2F start, D2D1_POINT_2F firstControl, D2D1_POINT_2F secondControl, D2D1_POINT_2F end,
      const D2D1_COLOR_F& color, float width) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    check(factory->CreatePathGeometry(&path), "create a path");
    check(path->Open(&sink), "open a path");
    sink->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddBezier(D2D1::BezierSegment(firstControl, secondControl, end));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    check(sink->Close(), "close a path");
    useColor(color, 1.0f);
    target->DrawGeometry(path.Get(), brush.Get(), width, roundStroke.Get());
  }

 private:
  void useColor(const D2D1_COLOR_F& color, float opacity) {
    brush->SetColor(color);
    brush->SetOpacity(opacity);
  }

  void fillRadial(const D2D1_GRADIENT_STOP* stops, int stopCount, const D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES& shape,
      float radius, float opacity) {
    ComPtr<ID2D1GradientStopCollection> collection;
    check(target->CreateGradientStopCollection(stops, static_cast<UINT32>(stopCount), &collection), "create a gradient");
    ComPtr<ID2D1RadialGradientBrush> radial;
    check(target->CreateRadialGradientBrush(shape, collection.Get(), &radial), "create a radial brush");
    radial->SetOpacity(opacity);
    target->FillEllipse(D2D1::Ellipse(shape.center, radius, radius), radial.Get());
  }

  ID2D1Factory* factory;
  ID2D1RenderTarget* target;
  ComPtr<ID2D1SolidColorBrush> brush;
  ComPtr<ID2D1SolidColorBrush> accent;
  ComPtr<ID2D1StrokeStyle> roundStroke;
};

void drawLegs(Painter& painter, const D2D1::Matrix3x2F& head, const Frame& frame) {
  const Leg legs[] = {
    {150.0f, 128.0f, 0.0f, false},
    {250.0f, 272.0f, 0.0f, false},
    {96.0f, 44.0f, frame.leftFootLift, true},
    {304.0f, 356.0f, frame.rightFootLift, true},
  };
  for (const Leg& leg : legs) {
    const D2D1_POINT_2F hip = head.TransformPoint(D2D1::Point2F(leg.hipX, 268.0f));
    const D2D1_POINT_2F foot = D2D1::Point2F(leg.footX, 420.0f - leg.lift);
    const float outward = leg.footX < leg.hipX ? -1.0f : 1.0f;
    const D2D1_POINT_2F upper = D2D1::Point2F(hip.x + outward * 4.0f, hip.y + 58.0f);
    const D2D1_POINT_2F lower = D2D1::Point2F(foot.x - outward * 20.0f, foot.y - 78.0f);
    painter.curve(hip, upper, lower, foot, outlineColor, leg.front ? 19.0f : 15.0f);
    painter.curve(hip, upper, lower, foot, leg.front ? shellColor : shadeColor, leg.front ? 9.0f : 6.0f);
  }
}

void drawMouth(Painter& painter, const Frame& frame) {
  constexpr int segments = 28;
  std::vector<D2D1_POINT_2F> lip;
  std::vector<D2D1_POINT_2F> light;
  for (int index = 0; index <= segments; ++index) {
    const float span = 2.0f * static_cast<float>(index) / static_cast<float>(segments) - 1.0f;
    const float arch = 1.0f - span * span;
    const float x = faceLeft + (span + 1.0f) * 100.0f;
    const float nearEdge = std::max(0.0f, 1.0f - (x - faceLeft) / 44.0f);
    const float wrap = -7.0f * nearEdge * nearEdge;
    const float bend = frame.mouthCurve * 9.0f * (arch - 0.5f);
    const float wave = std::sin(span * 7.0f + frame.seconds * 22.0f);
    lip.push_back(D2D1::Point2F(x, 206.0f + wrap + bend - frame.mouthLevel * 8.0f * arch));
    light.push_back(D2D1::Point2F(x, 219.0f + wrap + bend + frame.mouthLevel * 9.0f * arch * wave));
  }
  const D2D1_COLOR_F lightColor = D2D1::ColorF(frame.link->lightColor);
  const float pulse = frame.link->pulses ? 0.55f + 0.45f * std::sin(frame.seconds * 4.0f) : 1.0f;
  painter.line(light, lightColor, 17.0f, (0.12f + 0.3f * frame.mouthLevel) * pulse);
  painter.line(light, lightColor, 8.0f, pulse);
  painter.line(lip, outlineColor, 5.0f);
}

// The eye's place holds a power button while Galena waits to be pressed: a dark-rimmed disc with the power sign, in a
// slow halo of the link's colour.
void drawPowerButton(Painter& painter, const Frame& frame) {
  const D2D1_POINT_2F center = D2D1::Point2F(eyeX, eyeY);
  const float pulse = 0.55f + 0.45f * std::sin(frame.seconds * 3.0f);
  painter.ellipse(center, 27.0f, 27.0f, D2D1::ColorF(frame.link->lightColor), 0.4f * pulse);
  painter.ellipse(center, 20.0f, 20.0f, outlineColor);
  painter.ellipse(center, 15.5f, 15.5f, shellColor);
  painter.ring(center, 8.0f, outlineColor, 3.5f);
  painter.line({D2D1::Point2F(eyeX, eyeY - 10.0f), D2D1::Point2F(eyeX, eyeY - 5.0f)}, shellColor, 8.5f);
  painter.line({D2D1::Point2F(eyeX, eyeY - 12.0f), D2D1::Point2F(eyeX, eyeY - 4.0f)}, outlineColor, 3.5f);
}

// The knob turns through 270 degrees with 100, the voice as recorded, straight up at the tick.
void drawKnob(Painter& painter, const Frame& frame) {
  const D2D1_POINT_2F center = D2D1::Point2F(knobX, knobY);
  painter.line({D2D1::Point2F(knobX, knobY - knobRadius - 7.5f), D2D1::Point2F(knobX, knobY - knobRadius - 4.0f)}, knobInkColor,
    2.0f, 0.5f);
  painter.ellipse(center, knobRadius + 3.5f, knobRadius + 3.5f, highlightColor, 0.55f * frame.knobShown);
  painter.ellipse(center, knobRadius, knobRadius, knobInkColor);
  painter.ellipse(center, knobRadius - 1.8f, knobRadius - 1.8f, shellColor);
  const float turn = (static_cast<float>(frame.volume) - 100.0f) / 100.0f * 135.0f * pi / 180.0f;
  const D2D1_POINT_2F direction = D2D1::Point2F(std::sin(turn), -std::cos(turn));
  painter.line({D2D1::Point2F(knobX + direction.x * knobRadius * 0.25f, knobY + direction.y * knobRadius * 0.25f),
    D2D1::Point2F(knobX + direction.x * knobRadius * 0.68f, knobY + direction.y * knobRadius * 0.68f)}, knobInkColor, 2.2f);
}

void drawVolumeNumber(Painter& painter, IDWriteTextFormat* numberFormat, const Frame& frame, D2D1_POINT_2F knob) {
  const float left = knob.x + knobRadius + 6.0f;
  const D2D1_RECT_F pill = D2D1::RectF(left, knob.y - 13.0f, left + 44.0f, knob.y + 13.0f);
  painter.pill(pill, shellColor, knobInkColor, 1.8f, frame.knobShown);
  painter.text(std::to_wstring(frame.volume), pill, numberFormat, outlineColor, frame.knobShown);
}

void drawPinMark(Painter& painter, const UsageLight& usage, D2D1_POINT_2F center, float lightRadius) {
  if (usage.pinned) {
    painter.ring(center, lightRadius + pinGap, knobInkColor, pinWidth, pinOpacity * usage.shown);
  }
}

// Only the glow, the bloom and the core's whiteness follow the ebb's brightness; the hue holds.
void drawUsageLight(Painter& painter, const UsageLight& usage, D2D1_POINT_2F center) {
  if (usage.shown <= 0.0f) {
    return;
  }
  if (!usage.percent) {
    drawPinMark(painter, usage, center, unknownRadius);
    painter.ellipse(center, unknownRadius, unknownRadius, outlineColor, usage.shown);
    painter.ellipse(center, unknownRadius - unknownRing, unknownRadius - unknownRing, shellColor, usage.shown);
    return;
  }
  const D2D1_COLOR_F& light = lightOf(usage.band);
  const float brightness = usage.brightness;
  const float lit = usage.lit * usage.shown;
  if (lit > 0.0f) {
    painter.glow(center, ledRadius * 1.6f, 6.5f * (0.85f + 0.15f * brightness), 0.75f * glowGain * brightness, light, lit);
    painter.glow(center, ledRadius * 1.1f, 2.4f, glowGain * brightness, light, lit);
  }
  drawPinMark(painter, usage, center, ledRadius);
  painter.ellipse(center, ledRadius, ledRadius, outlineColor, usage.shown);
  const float core = ledRadius - ledRing;
  if (usage.lit < 1.0f) {
    painter.shine(center, core, mixed(unlitColor, white, 0.12f), unlitColor, usage.shown);
  }
  if (lit > 0.0f) {
    painter.shine(center, core, mixed(light, white, 0.7f * (0.55f + 0.45f * brightness)), mixed(light, black, 0.05f), lit);
  }
}

void drawUsagePill(Painter& painter, const Lettering& lettering, const UsageLight& usage, const std::wstring& label, D2D1_POINT_2F led) {
  const std::wstring value = usage.percent ? std::to_wstring(*usage.percent) + L"%" : L"n/a";
  const std::wstring words = label + value;
  constexpr float pillHeight = 26.0f;
  constexpr float padding = 10.0f;
  ComPtr<IDWriteTextLayout> layout;
  check(lettering.factory->CreateTextLayout(words.c_str(), static_cast<UINT32>(words.size()), lettering.label, 400.0f, pillHeight,
    &layout), "lay out the usage");
  const DWRITE_TEXT_RANGE valueRange{static_cast<UINT32>(label.size()), static_cast<UINT32>(value.size())};
  check(layout->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, valueRange), "embolden the usage");
  DWRITE_TEXT_METRICS metrics{};
  check(layout->GetMetrics(&metrics), "measure the usage");
  const float left = led.x + 21.0f;
  const D2D1_RECT_F pill = D2D1::RectF(left, led.y - pillHeight / 2.0f, left + metrics.width + 2.0f * padding, led.y + pillHeight / 2.0f);
  painter.pill(pill, shellColor, usage.pinned ? outlineColor : knobInkColor, usage.pinned ? 2.6f : 1.8f, usage.pill);
  painter.layout(layout.Get(), D2D1::Point2F(left + padding, pill.top), valueRange, outlineColor, inkOf(usage), usage.pill);
}

void drawEye(Painter& painter, const Frame& frame) {
  if (frame.powerButton) {
    drawPowerButton(painter, frame);
    return;
  }
  const D2D1_POINT_2F eye = D2D1::Point2F(eyeX + frame.gazeX, eyeY + frame.gazeY);
  const float radius = 13.0f * frame.eyeSize;
  if (frame.eyeOpen < 0.08f) {
    painter.line({D2D1::Point2F(eye.x - radius, eye.y), D2D1::Point2F(eye.x + radius, eye.y)}, outlineColor, 5.0f);
    return;
  }
  painter.ellipse(eye, radius, radius, outlineColor);
  painter.ellipse(D2D1::Point2F(eye.x - radius * 0.32f, eye.y - radius * 0.34f), radius * 0.2f, radius * 0.2f, shellColor);
  if (frame.eyeOpen < 0.98f) {
    const float lid = eye.y - radius + (1.0f - frame.eyeOpen) * 2.0f * radius;
    painter.rectangle(eye.x - radius - 2.0f, eye.y - radius - 2.0f, eye.x + radius + 2.0f, lid, shellColor);
    painter.line({D2D1::Point2F(eye.x - radius * 1.05f, lid), D2D1::Point2F(eye.x + radius * 1.05f, lid)}, outlineColor, 4.0f);
  }
}

}

D2D1_POINT_2F powerButtonPoint(const Frame& frame, float scale) {
  return onCanvas(frame, scale, D2D1::Point2F(eyeX, eyeY));
}

D2D1_POINT_2F knobPoint(const Frame& frame, float scale) {
  return onCanvas(frame, scale, D2D1::Point2F(knobX, knobY));
}

bool onUsagePanel(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint) {
  D2D1::Matrix3x2F toHead = headPlacement(frame, scale);
  if (!toHead.Invert()) {
    return false;
  }
  const D2D1_POINT_2F onHead = toHead.TransformPoint(canvasPoint);
  return onHead.x >= usagePanel.left && onHead.x <= usagePanel.right && onHead.y >= usagePanel.top && onHead.y <= usagePanel.bottom;
}

void drawCharacter(ID2D1Factory* factory, ID2D1RenderTarget* target, const Lettering& lettering, const Frame& frame, float scale) {
  Painter painter(factory, target);
  const auto ground = D2D1::Matrix3x2F::Scale(scale, scale);
  const auto world = D2D1::Matrix3x2F::Translation(0.0f, -frame.hopHeight) * ground;
  const auto head = headTransform(frame);

  target->SetTransform(ground);
  const float shadowSize = 1.0f - frame.hopHeight / 110.0f;
  painter.ellipse(D2D1::Point2F(200.0f, 424.0f), 150.0f * shadowSize, 9.0f * shadowSize, shadowColor, 0.16f);

  target->SetTransform(world);
  drawLegs(painter, head, frame);

  target->SetTransform(head * world);
  // A layered window lets clicks through wherever it is fully transparent, so the knob's reach is painted all but invisibly.
  painter.ellipse(D2D1::Point2F(knobX, knobY), knobReach, knobReach, shadowColor, 2.0f / 255.0f);
  painter.box(78.0f, 244.0f, 322.0f, 276.0f, 13.0f, shellColor, 8.0f);
  painter.box(292.0f, 80.0f, 356.0f, 240.0f, 24.0f, shadeColor, 8.0f);
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    drawUsageLight(painter, frame.usage[index], D2D1::Point2F(ledX, ledYs[index]));
  }
  painter.box(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f, shellColor, 10.0f);
  drawMouth(painter, frame);
  painter.outline(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f, 10.0f);
  drawEye(painter, frame);
  drawKnob(painter, frame);

  target->SetTransform(world);
  if (frame.knobShown > 0.0f) {
    drawVolumeNumber(painter, lettering.number, frame, head.TransformPoint(D2D1::Point2F(knobX, knobY)));
  }
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    if (frame.usage[index].pill > 0.0f) {
      drawUsagePill(painter, lettering, frame.usage[index], ledLabels[index], head.TransformPoint(D2D1::Point2F(ledX, ledYs[index])));
    }
  }
  target->SetTransform(D2D1::Matrix3x2F::Identity());
}
