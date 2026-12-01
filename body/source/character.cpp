#include "character.h"

#include <algorithm>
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

D2D1::Matrix3x2F headTransform(const Frame& frame) {
  return D2D1::Matrix3x2F::Rotation(frame.tiltDegrees, D2D1::Point2F(200.0f, 262.0f))
    * D2D1::Matrix3x2F::Translation(0.0f, frame.headDrop);
}

D2D1_POINT_2F onCanvas(const Frame& frame, float scale, D2D1_POINT_2F onHead) {
  const auto place = headTransform(frame) * D2D1::Matrix3x2F::Translation(0.0f, -frame.hopHeight) * D2D1::Matrix3x2F::Scale(scale, scale);
  return place.TransformPoint(onHead);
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
    const auto rounded = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
      D2D1_LINE_JOIN_ROUND);
    check(factory->CreateStrokeStyle(rounded, nullptr, 0, &roundStroke), "create the stroke style");
  }

  void ellipse(D2D1_POINT_2F center, float radiusX, float radiusY, const D2D1_COLOR_F& color, float opacity = 1.0f) {
    useColor(color, opacity);
    target->FillEllipse(D2D1::Ellipse(center, radiusX, radiusY), brush.Get());
  }

  void ring(D2D1_POINT_2F center, float radius, const D2D1_COLOR_F& color, float width) {
    useColor(color, 1.0f);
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

  ID2D1Factory* factory;
  ID2D1RenderTarget* target;
  ComPtr<ID2D1SolidColorBrush> brush;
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

void drawCharacter(ID2D1Factory* factory, ID2D1RenderTarget* target, IDWriteTextFormat* numberFormat, const Frame& frame,
    float scale) {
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
  painter.box(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f, shellColor, 10.0f);
  drawMouth(painter, frame);
  painter.outline(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f, 10.0f);
  drawEye(painter, frame);
  drawKnob(painter, frame);

  if (frame.knobShown > 0.0f) {
    target->SetTransform(world);
    drawVolumeNumber(painter, numberFormat, frame, head.TransformPoint(D2D1::Point2F(knobX, knobY)));
  }
  target->SetTransform(D2D1::Matrix3x2F::Identity());
}
