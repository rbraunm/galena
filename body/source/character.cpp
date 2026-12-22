#include "character.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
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
constexpr float letterX = 238.0f;
constexpr float letterHalfWidth = 24.0f;
constexpr float letterHeight = 46.0f;
constexpr float letterLength = 60.0f;
constexpr float slotY = 78.0f;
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
const D2D1_COLOR_F amberInk = D2D1::ColorF(0xa06200);
const D2D1_COLOR_F redInk = D2D1::ColorF(0xb2261e);
const D2D1_COLOR_F unknownInk = D2D1::ColorF(0xa59c8a);
const D2D1_COLOR_F white = D2D1::ColorF(0xffffff);
const D2D1_COLOR_F black = D2D1::ColorF(0x000000);
const D2D1_COLOR_F catMouthColor = D2D1::ColorF(0x2fb344);
const D2D1_COLOR_F tapeColor = D2D1::ColorF(0x6b3b1f);
const D2D1_COLOR_F pencilColor = D2D1::ColorF(0xf5c518);
const D2D1_COLOR_F woodColor = D2D1::ColorF(0xe9c896);
const D2D1_COLOR_F paperColor = D2D1::ColorF(0xfffdf6);
const D2D1_COLOR_F boostGreen = D2D1::ColorF(0x2fb344);
constexpr float pillRight = 466.0f;
constexpr float catHomeX = 414.0f;
constexpr float catGroundY = 425.0f;
constexpr float catHalfWidth = 35.0f;
constexpr float catEdge = 4.5f;
constexpr float catRun = 330.0f;
constexpr float birdX = 130.0f;
constexpr float perchY = 51.0f;
constexpr float emptyReel = 5.2f;
constexpr float fullReel = 10.0f;
constexpr float boostX = 78.0f;
constexpr float boostY = 87.0f;
constexpr float boostRadius = 15.0f;
constexpr float bulbLineY = 61.0f;
constexpr float bulbDrop = 16.0f;
constexpr std::array<float, 8> bulbLinePins = {58.0f, 95.0f, 132.0f, 169.0f, 206.0f, 243.0f, 280.0f, 312.0f};
constexpr int tallestStack = 3;
constexpr float lidOverhang = 2.5f;
using Antenna = std::array<D2D1_POINT_2F, 4>;
constexpr Antenna antennaUp = {{{0.0f, 0.0f}, {0.0f, -16.0f}, {0.0f, -32.0f}, {0.0f, -46.0f}}};
constexpr Antenna antennaBent = {{{0.0f, 0.0f}, {0.0f, -30.0f}, {6.0f, -42.0f}, {26.0f, -42.0f}}};
constexpr Antenna antennaDown = {{{0.0f, 0.0f}, {20.0f, -9.0f}, {46.0f, -8.0f}, {46.0f, 30.0f}}};

D2D1::Matrix3x2F groundMatrix(float scale) {
  return D2D1::Matrix3x2F::Translation(0.0f, canvasTop) * D2D1::Matrix3x2F::Scale(scale, scale);
}

D2D1::Matrix3x2F headTransform(const Frame& frame) {
  return D2D1::Matrix3x2F::Rotation(frame.tiltDegrees, D2D1::Point2F(200.0f, 262.0f))
    * D2D1::Matrix3x2F::Translation(0.0f, frame.headDrop);
}

D2D1::Matrix3x2F headPlacement(const Frame& frame, float scale) {
  return headTransform(frame) * D2D1::Matrix3x2F::Translation(0.0f, -frame.hopHeight) * groundMatrix(scale);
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

const D2D1_COLOR_F& inkOf(std::optional<int> percent, UsageBand band) {
  if (!percent) {
    return unknownInk;
  }
  switch (band) {
    case UsageBand::amber:
      return amberInk;
    case UsageBand::red:
      return redInk;
    default:
      return outlineColor;
  }
}

struct Accent {
  DWRITE_TEXT_RANGE range;
  D2D1_COLOR_F color;
};

struct PillPart {
  std::wstring label;
  std::optional<int> percent;
  D2D1_COLOR_F ink;
};

enum class PillSide { rightOf, leftOf, centredOn };

struct Bezier {
  D2D1_POINT_2F firstControl;
  D2D1_POINT_2F secondControl;
  D2D1_POINT_2F end;
};

struct Parcel {
  float x;
  float floorY;
  float width;
  float boxHeight;
  float lidHeight;
  float ribbonWidth;
  float bow;
  float edge;
};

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

  void ring(D2D1_POINT_2F center, float radius, const D2D1_COLOR_F& color, float width, float opacity = 1.0f) {
    useColor(color, opacity);
    target->DrawEllipse(D2D1::Ellipse(center, radius, radius), brush.Get(), width);
  }

  void rectangle(float left, float top, float right, float bottom, const D2D1_COLOR_F& color) {
    useColor(color, 1.0f);
    target->FillRectangle(D2D1::RectF(left, top, right, bottom), brush.Get());
  }

  void box(float left, float top, float right, float bottom, float radius, const D2D1_COLOR_F& fill, float outlineWidth) {
    roundedFill(left, top, right, bottom, radius, fill);
    outline(left, top, right, bottom, radius, outlineWidth);
  }

  void roundedFill(float left, float top, float right, float bottom, float radius, const D2D1_COLOR_F& fill) {
    useColor(fill, 1.0f);
    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, top, right, bottom), radius, radius), brush.Get());
  }

  void polygon(const std::vector<D2D1_POINT_2F>& points, const D2D1_COLOR_F& fill, float outlineWidth) {
    const ComPtr<ID2D1PathGeometry> path = pathThrough(points, true);
    useColor(fill, 1.0f);
    target->FillGeometry(path.Get(), brush.Get());
    if (outlineWidth > 0.0f) {
      useColor(outlineColor, 1.0f);
      target->DrawGeometry(path.Get(), brush.Get(), outlineWidth, roundStroke.Get());
    }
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

  void layout(IDWriteTextLayout* words, D2D1_POINT_2F origin, const std::vector<Accent>& accents, const D2D1_COLOR_F& color,
      float opacity) {
    useColor(color, opacity);
    std::vector<ComPtr<ID2D1SolidColorBrush>> inks;
    for (const Accent& accent : accents) {
      ComPtr<ID2D1SolidColorBrush> ink;
      check(target->CreateSolidColorBrush(accent.color, &ink), "create an accent brush");
      ink->SetOpacity(opacity);
      check(words->SetDrawingEffect(ink.Get(), accent.range), "colour the text");
      inks.push_back(ink);
    }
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

  void line(const std::vector<D2D1_POINT_2F>& points, const D2D1_COLOR_F& color, float width, float opacity = 1.0f,
      bool closed = false) {
    const ComPtr<ID2D1PathGeometry> path = pathThrough(points, closed);
    useColor(color, opacity);
    target->DrawGeometry(path.Get(), brush.Get(), width, roundStroke.Get());
  }

  void curve(D2D1_POINT_2F start, D2D1_POINT_2F firstControl, D2D1_POINT_2F secondControl, D2D1_POINT_2F end,
      const D2D1_COLOR_F& color, float width, float opacity = 1.0f) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    check(factory->CreatePathGeometry(&path), "create a path");
    check(path->Open(&sink), "open a path");
    sink->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddBezier(D2D1::BezierSegment(firstControl, secondControl, end));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    check(sink->Close(), "close a path");
    useColor(color, opacity);
    target->DrawGeometry(path.Get(), brush.Get(), width, roundStroke.Get());
  }

  void loop(D2D1_POINT_2F start, const std::vector<Bezier>& bends, const D2D1_COLOR_F& fill, float outlineWidth) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    check(factory->CreatePathGeometry(&path), "create a path");
    check(path->Open(&sink), "open a path");
    sink->BeginFigure(start, D2D1_FIGURE_BEGIN_FILLED);
    for (const Bezier& bend : bends) {
      sink->AddBezier(D2D1::BezierSegment(bend.firstControl, bend.secondControl, bend.end));
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    check(sink->Close(), "close a path");
    useColor(fill, 1.0f);
    target->FillGeometry(path.Get(), brush.Get());
    useColor(outlineColor, 1.0f);
    target->DrawGeometry(path.Get(), brush.Get(), outlineWidth, roundStroke.Get());
  }

  // Until unclip, everything drawn shows together at this opacity.
  void fadeTo(float opacity) {
    check(target->CreateLayer(&layer), "create the fading layer");
    target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
      D2D1::IdentityMatrix(), opacity), layer.Get());
  }

  // Until unclip, everything drawn stays inside the rounded box.
  void clipTo(float left, float top, float right, float bottom, float radius) {
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    check(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(D2D1::RectF(left, top, right, bottom), radius, radius), &shape),
      "create the clip");
    check(target->CreateLayer(&layer), "create the clip layer");
    target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), layer.Get());
  }

  void unclip() {
    target->PopLayer();
    layer.Reset();
  }

 private:
  ComPtr<ID2D1PathGeometry> pathThrough(const std::vector<D2D1_POINT_2F>& points, bool closed) {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    check(factory->CreatePathGeometry(&path), "create a path");
    check(path->Open(&sink), "open a path");
    sink->BeginFigure(points.front(), closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLines(points.data() + 1, static_cast<UINT32>(points.size() - 1));
    sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    check(sink->Close(), "close a path");
    return path;
  }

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
  ComPtr<ID2D1Layer> layer;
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

// A question waiting to be opened is a letter coming sideways out of a slot cut into the face just inside its top edge,
// flap to the left and seal in blue (the link's colour belongs to the session). It stands clear of the bird's perch.
void drawLetter(Painter& painter) {
  const float left = letterX - letterHalfWidth;
  const float right = letterX + letterHalfWidth;
  const float top = slotY - letterHeight;
  const float bottom = top + letterLength;
  const D2D1_POINT_2F apex = D2D1::Point2F(left + 24.0f, top + letterLength / 2.0f);
  painter.roundedFill(left - 8.0f, slotY - 5.0f, right + 8.0f, slotY + 5.0f, 5.0f, outlineColor);
  painter.clipTo(left - 6.0f, top - 6.0f, right + 6.0f, slotY, 0.0f);
  painter.box(left, top, right, bottom, 5.0f, paperColor, 7.0f);
  painter.line({D2D1::Point2F(left + 7.0f, top + 6.0f), apex, D2D1::Point2F(left + 7.0f, bottom - 6.0f)}, outlineColor, 5.0f);
  painter.ellipse(apex, 6.0f, 6.0f, calmLight);
  painter.unclip();
  painter.line({D2D1::Point2F(left - 4.0f, slotY + 2.0f), D2D1::Point2F(right + 4.0f, slotY + 2.0f)}, outlineColor, 7.0f);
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
  painter.glow(center, ledRadius * 1.6f, 6.5f * (0.85f + 0.15f * brightness), 0.75f * glowGain * brightness, light, usage.shown);
  painter.glow(center, ledRadius * 1.1f, 2.4f, glowGain * brightness, light, usage.shown);
  drawPinMark(painter, usage, center, ledRadius);
  painter.ellipse(center, ledRadius, ledRadius, outlineColor, usage.shown);
  painter.shine(center, ledRadius - ledRing, mixed(light, white, 0.7f * (0.55f + 0.45f * brightness)), mixed(light, black, 0.05f),
    usage.shown);
}

// A pill of words, its accents in inks of their own, beside an anchor on the side given or centred on it.
void drawWordsPill(Painter& painter, const Lettering& lettering, const std::wstring& words, const std::vector<Accent>& accents,
    D2D1_POINT_2F anchor, PillSide side, bool pinned, float opacity) {
  constexpr float pillHeight = 26.0f;
  constexpr float padding = 10.0f;
  ComPtr<IDWriteTextLayout> layout;
  check(lettering.factory->CreateTextLayout(words.c_str(), static_cast<UINT32>(words.size()), lettering.label, 400.0f, pillHeight,
    &layout), "lay out the words");
  for (const Accent& accent : accents) {
    check(layout->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, accent.range), "embolden the words");
  }
  DWRITE_TEXT_METRICS metrics{};
  check(layout->GetMetrics(&metrics), "measure the words");
  const float width = metrics.width + 2.0f * padding;
  const float left = side == PillSide::rightOf ? anchor.x : side == PillSide::leftOf ? anchor.x - width
    : std::clamp(anchor.x - width / 2.0f, canvasWidth - pillRight, pillRight - width);
  const D2D1_RECT_F pill = D2D1::RectF(left, anchor.y - pillHeight / 2.0f, left + width, anchor.y + pillHeight / 2.0f);
  painter.pill(pill, shellColor, pinned ? outlineColor : knobInkColor, pinned ? 2.6f : 1.8f, opacity);
  painter.layout(layout.Get(), D2D1::Point2F(left + padding, pill.top), accents, outlineColor, opacity);
}

// A pill of labelled percents, each percent in the ink of its band.
void drawLabelPill(Painter& painter, const Lettering& lettering, const std::vector<PillPart>& parts, D2D1_POINT_2F anchor,
    PillSide side, bool pinned, float opacity) {
  std::wstring words;
  std::vector<Accent> accents;
  for (const PillPart& part : parts) {
    if (!words.empty()) {
      words += L" \u00b7 ";
    }
    words += part.label;
    const std::wstring value = part.percent ? std::to_wstring(*part.percent) + L"%" : L"n/a";
    accents.push_back(Accent{DWRITE_TEXT_RANGE{static_cast<UINT32>(words.size()), static_cast<UINT32>(value.size())}, part.ink});
    words += value;
  }
  drawWordsPill(painter, lettering, words, accents, anchor, side, pinned, opacity);
}

struct CatPlace {
  float x;
  float facing;
  float lift;
};

struct CatShape {
  bool asleep;
  float top;
  float bottom;
  Antenna antenna;
};

bool catShown(const CodexPet& cat) {
  return cat.session || cat.week;
}

// The zoomies run under Galena and back, facing the way they go.
CatPlace catPlace(const CodexPet& cat) {
  if (!cat.zoomies) {
    return CatPlace{catHomeX, 1.0f, 0.0f};
  }
  const float progress = std::min(1.0f, *cat.zoomies / zoomiesSeconds);
  return CatPlace{catHomeX - catRun * std::sin(pi * progress), progress < 0.5f ? -1.0f : 1.0f,
    5.0f * std::abs(std::sin(progress * 2.0f * pi * 7.0f))};
}

D2D1::Matrix3x2F catMatrix(const CatPlace& place) {
  return D2D1::Matrix3x2F::Scale(place.facing, 1.0f) * D2D1::Matrix3x2F::Translation(place.x, catGroundY - place.lift);
}

D2D1_POINT_2F between(D2D1_POINT_2F from, D2D1_POINT_2F to, float share) {
  return D2D1::Point2F(from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share);
}

// The antenna droops with the session used: straight up when it is fresh, hanging to the floor when it is spent.
CatShape catShape(const Frame& frame) {
  const CodexPet& cat = frame.pets.codex;
  CatShape shape{};
  shape.asleep = !frame.pets.awake || (cat.session && *cat.session >= 100);
  shape.bottom = shape.asleep ? -2.0f : -11.0f;
  shape.top = shape.bottom - (shape.asleep ? 36.0f : 40.0f);
  const float droop = cat.session ? static_cast<float>(*cat.session) / 100.0f : 0.0f;
  const Antenna& from = droop < 0.5f ? antennaUp : antennaBent;
  const Antenna& to = droop < 0.5f ? antennaBent : antennaDown;
  const float share = droop < 0.5f ? droop / 0.5f : (droop - 0.5f) / 0.5f;
  const D2D1_POINT_2F base = D2D1::Point2F(-4.0f, shape.top);
  for (std::size_t index = 0; index < shape.antenna.size(); ++index) {
    const D2D1_POINT_2F offset = between(from[index], to[index], share);
    shape.antenna[index] = D2D1::Point2F(base.x + offset.x, base.y + offset.y);
  }
  return shape;
}

// The ear's edge as traced from the concept drawing, from the side inward, in widths of the concept's body on both axes
// so that it keeps the concept's proportions.
constexpr std::array<D2D1_POINT_2F, 16> earProfile = {{
  {0.000f, -0.0056f}, {0.003f, -0.0168f}, {0.007f, -0.0285f}, {0.011f, -0.0397f},
  {0.028f, -0.0594f}, {0.045f, -0.0664f}, {0.062f, -0.0678f}, {0.079f, -0.0622f},
  {0.096f, -0.0552f}, {0.113f, -0.0439f}, {0.130f, -0.0355f}, {0.147f, -0.0271f},
  {0.164f, -0.0182f}, {0.181f, -0.0098f}, {0.198f, -0.0042f}, {0.215f, 0.0014f}}};
// The cat is narrower for its height than the concept, so the traced ear is drawn larger than its share of the width.
constexpr float earSpan = 2.0f * catHalfWidth * 1.4f;

std::vector<D2D1_POINT_2F> catEar(float top, float side) {
  const auto at = [side, top](float fromEdge, float y) { return D2D1::Point2F(side * (catHalfWidth - fromEdge), top + y); };
  std::vector<D2D1_POINT_2F> ear = {at(0.0f, 12.0f)};
  for (const D2D1_POINT_2F& point : earProfile) {
    ear.push_back(at(point.x * earSpan, point.y * earSpan));
  }
  ear.push_back(at(earProfile.back().x * earSpan, 12.0f));
  return ear;
}

void drawCatEye(Painter& painter, const Frame& frame, const CatShape& shape) {
  const D2D1_POINT_2F eye = D2D1::Point2F(catHalfWidth * 0.5f, shape.top + (shape.bottom - shape.top) * 0.55f);
  if (shape.asleep) {
    painter.curve(D2D1::Point2F(eye.x - 6.0f, eye.y - 1.0f), D2D1::Point2F(eye.x - 3.0f, eye.y + 4.0f),
      D2D1::Point2F(eye.x + 3.0f, eye.y + 4.0f), D2D1::Point2F(eye.x + 6.0f, eye.y - 1.0f), outlineColor, 3.0f);
    return;
  }
  if (std::fmod(frame.seconds + 3.0f, 6.5f) < 0.18f) {
    painter.line({D2D1::Point2F(eye.x - 6.5f, eye.y), D2D1::Point2F(eye.x + 6.5f, eye.y)}, outlineColor, 3.2f);
    return;
  }
  painter.ellipse(eye, 6.5f, 6.5f, outlineColor);
  painter.ellipse(D2D1::Point2F(eye.x + 1.6f, eye.y + 2.2f), 1.4f, 1.4f, shellColor);
  painter.rectangle(eye.x - 8.0f, eye.y - 8.0f, eye.x + 8.0f, eye.y - 0.5f, shellColor);
  painter.line({D2D1::Point2F(eye.x - 7.5f, eye.y - 0.5f), D2D1::Point2F(eye.x + 7.5f, eye.y - 0.5f)}, outlineColor, 3.2f);
}

// The mouth runs from the face's left edge and wraps into it, as Galena's does: a dark lip over a line of light, both
// shaped like a small w.
void drawCatMouth(Painter& painter, const CatShape& shape) {
  constexpr int segments = 24;
  const float start = -catHalfWidth;
  const float end = -4.0f;
  const float level = shape.top + (shape.bottom - shape.top) * 0.6f;
  std::vector<D2D1_POINT_2F> lip;
  std::vector<D2D1_POINT_2F> light;
  for (int index = 0; index <= segments; ++index) {
    const float x = start + (end - start) * static_cast<float>(index) / segments;
    const float nearEdge = std::max(0.0f, 1.0f - (x + catHalfWidth) / 9.0f);
    const float pastWrap = std::clamp((x - start - 5.0f) / (end - start - 5.0f), 0.0f, 1.0f);
    const float y = level - 5.0f * nearEdge * nearEdge + 3.0f * std::abs(std::sin(2.0f * pi * pastWrap));
    lip.push_back(D2D1::Point2F(x, y));
    light.push_back(D2D1::Point2F(x, y + 4.2f));
  }
  const float opacity = shape.asleep ? 0.45f : 1.0f;
  painter.line(light, catMouthColor, 5.0f, 0.22f * opacity);
  painter.line(light, catMouthColor, 2.8f, opacity);
  painter.line(lip, outlineColor, 2.4f);
  // The mouth's ends tuck under the face's left edge, painted again over them.
  painter.line({D2D1::Point2F(-catHalfWidth - catEdge / 2.0f, shape.top + 12.0f),
    D2D1::Point2F(-catHalfWidth - catEdge / 2.0f, shape.bottom - 12.0f)}, outlineColor, catEdge);
}

void drawAntennaTip(Painter& painter, const CodexPet& cat, D2D1_POINT_2F tip) {
  // The window takes the pointer only where something is drawn, so the tip's reach is painted all but invisibly.
  painter.ellipse(tip, 11.0f, 11.0f, shadowColor, 2.0f / 255.0f);
  if (!cat.week) {
    painter.ellipse(tip, 5.2f, 5.2f, outlineColor);
    painter.ellipse(tip, 3.4f, 3.4f, shellColor);
    return;
  }
  const D2D1_COLOR_F& light = lightOf(cat.weekBand);
  painter.glow(tip, 6.0f, 4.0f, glowGain * 0.8f * cat.brightness, light, 1.0f);
  painter.ellipse(tip, 5.4f, 5.4f, outlineColor);
  painter.shine(tip, 4.0f, mixed(light, white, 0.6f * (0.55f + 0.45f * cat.brightness)), mixed(light, black, 0.05f), 1.0f);
}

void drawCodexPet(ID2D1RenderTarget* target, Painter& painter, const Lettering& lettering, const Frame& frame,
    const D2D1::Matrix3x2F& ground) {
  const CodexPet& cat = frame.pets.codex;
  const CatPlace place = catPlace(cat);
  const CatShape shape = catShape(frame);
  const float half = catHalfWidth;
  const float top = shape.top;
  target->SetTransform(ground);
  painter.ellipse(D2D1::Point2F(place.x, catGroundY + 1.0f), 36.0f, 4.5f, shadowColor, 0.14f);
  target->SetTransform(catMatrix(place) * ground);
  if (!shape.asleep) {
    for (const float x : {-25.0f, -12.0f, 12.0f, 25.0f}) {
      painter.ellipse(D2D1::Point2F(x, -5.0f), 7.5f, 7.5f, outlineColor);
      painter.ellipse(D2D1::Point2F(x, -5.0f), 5.0f, 5.0f, shellColor);
    }
  }
  if (cat.zoomies) {
    for (const float y : {top + 10.0f, top + 20.0f, top + 30.0f}) {
      painter.line({D2D1::Point2F(-half - 8.0f, y), D2D1::Point2F(-half - 22.0f, y)}, outlineColor, 2.4f, 0.6f);
    }
  }
  const std::vector<D2D1_POINT_2F> leftEar = catEar(top, -1.0f);
  const std::vector<D2D1_POINT_2F> rightEar = catEar(top, 1.0f);
  // The outline goes down first and the fill over it, so that ears and body share one silhouette.
  painter.line(leftEar, outlineColor, 2.0f * catEdge, 1.0f, true);
  painter.line(rightEar, outlineColor, 2.0f * catEdge, 1.0f, true);
  painter.outline(-half, top, half, shape.bottom, 12.0f, 2.0f * catEdge);
  painter.polygon(leftEar, shellColor, 0.0f);
  painter.polygon(rightEar, shellColor, 0.0f);
  painter.roundedFill(-half, top, half, shape.bottom, 12.0f, shellColor);
  drawCatMouth(painter, shape);
  drawCatEye(painter, frame, shape);
  const Antenna& antenna = shape.antenna;
  painter.curve(antenna[0], antenna[1], antenna[2], antenna[3], outlineColor, 3.4f);
  painter.ellipse(antenna[0], 5.5f, 3.5f, outlineColor);
  drawAntennaTip(painter, cat, antenna[3]);
  if (shape.asleep) {
    const float drift = frame.pets.awake ? std::fmod(frame.seconds * 0.6f, 1.0f) : 0.3f;
    const float y = top - 22.0f - 12.0f * drift;
    painter.text(L"z", D2D1::RectF(4.0f, y - 10.0f, 24.0f, y + 10.0f), lettering.number, outlineColor,
      1.0f - 0.8f * drift);
  }
}

void drawCodexPill(Painter& painter, const Lettering& lettering, const Frame& frame) {
  const CodexPet& cat = frame.pets.codex;
  const CatPlace place = catPlace(cat);
  const CatShape shape = catShape(frame);
  const D2D1_POINT_2F tip = catMatrix(place).TransformPoint(shape.antenna[3]);
  const float above = std::min(tip.y - 8.0f, catGroundY - place.lift + shape.top - 11.0f) - 20.0f;
  drawLabelPill(painter, lettering, {PillPart{L"Session ", cat.session, inkOf(cat.session, cat.sessionBand)},
    PillPart{L"Week ", cat.week, inkOf(cat.week, cat.weekBand)}}, D2D1::Point2F(pillRight, above), PillSide::leftOf, false, cat.pill);
}

struct BirdPose {
  float lift;
  float tiltDegrees;
  float flap;
  float spin;
  float used;
  bool landed;
};

// The reels hold the month's credits as tape: unused on the left, used on the right. Speaking, the bird hovers and its
// reels turn; running low, it wobbles; out, it has landed with its tape gone slack; a new month rewinds the tape.
BirdPose birdPose(const Frame& frame) {
  const VoicePet& bird = frame.pets.voice;
  const float used = static_cast<float>(*bird.used) / 100.0f;
  BirdPose pose{0.0f, 0.0f, 0.0f, 0.0f, used, *bird.used >= 100};
  const float seconds = frame.seconds;
  if (bird.rewind) {
    const float progress = std::min(1.0f, *bird.rewind / rewindSeconds);
    const float from = static_cast<float>(bird.rewindFrom) / 100.0f;
    pose.used = from + (used - from) * progress * progress * (3.0f - 2.0f * progress);
    pose.spin = -seconds * 18.0f;
  }
  if (pose.landed) {
    pose.lift = -4.5f;
    return pose;
  }
  if (!frame.pets.awake) {
    return pose;
  }
  if (frame.pets.speaking) {
    pose.lift = 8.0f + 2.0f * std::sin(seconds * 5.0f);
    pose.flap = std::sin(seconds * 2.0f * pi * 9.0f);
    if (!bird.rewind) {
      pose.spin = seconds * 3.0f;
    }
  }
  if (bird.band != UsageBand::calm) {
    pose.tiltDegrees = 5.0f * std::sin(seconds * 3.0f);
  }
  return pose;
}

D2D1::Matrix3x2F birdMatrix(const BirdPose& pose) {
  return D2D1::Matrix3x2F::Rotation(pose.tiltDegrees, D2D1::Point2F(0.0f, -20.0f))
    * D2D1::Matrix3x2F::Translation(birdX, perchY - pose.lift);
}

void drawTape(Painter& painter, D2D1_POINT_2F start, D2D1_POINT_2F firstControl, D2D1_POINT_2F secondControl, D2D1_POINT_2F end) {
  painter.curve(start, firstControl, secondControl, end, outlineColor, 5.2f);
  painter.curve(start, firstControl, secondControl, end, tapeColor, 2.8f);
}

// A wing is a loop of tape, pinched where it leaves the cassette.
void drawWing(Painter& painter, D2D1_POINT_2F anchor, float degrees, float length, float width) {
  constexpr int segments = 28;
  const float angle = degrees * pi / 180.0f;
  const D2D1_POINT_2F along = D2D1::Point2F(std::sin(angle), -std::cos(angle));
  const D2D1_POINT_2F across = D2D1::Point2F(-along.y, along.x);
  std::vector<D2D1_POINT_2F> loop;
  for (int index = 0; index < segments; ++index) {
    const float turn = 2.0f * pi * static_cast<float>(index) / segments;
    const float reach = (1.0f - std::cos(turn)) * 0.5f;
    const float side = std::sin(turn) * 0.6f * width * std::sqrt(reach);
    loop.push_back(D2D1::Point2F(anchor.x + along.x * reach * length + across.x * side,
      anchor.y + along.y * reach * length + across.y * side));
  }
  painter.line(loop, outlineColor, 5.2f, 1.0f, true);
  painter.line(loop, tapeColor, 2.8f, 1.0f, true);
}

void drawReel(Painter& painter, D2D1_POINT_2F center, float tape, float spin) {
  painter.ellipse(center, tape, tape, tapeColor);
  painter.ellipse(center, 4.4f, 4.4f, shellColor);
  painter.ring(center, 4.4f, outlineColor, 1.1f);
  for (int spoke = 0; spoke < 3; ++spoke) {
    const float angle = spin + 2.0f * pi * static_cast<float>(spoke) / 3.0f;
    const D2D1_POINT_2F direction = D2D1::Point2F(std::cos(angle), std::sin(angle));
    painter.line({D2D1::Point2F(center.x + direction.x * 2.0f, center.y + direction.y * 2.0f),
      D2D1::Point2F(center.x + direction.x * 3.5f, center.y + direction.y * 3.5f)}, knobInkColor, 1.0f);
  }
  painter.ellipse(center, 1.6f, 1.6f, outlineColor);
}

float reelRadius(float share) {
  return std::sqrt(emptyReel * emptyReel + share * (fullReel * fullReel - emptyReel * emptyReel));
}

void drawVoicePet(ID2D1RenderTarget* target, Painter& painter, const Frame& frame, const D2D1::Matrix3x2F& headWorld) {
  const BirdPose pose = birdPose(frame);
  target->SetTransform(birdMatrix(pose) * headWorld);
  if (pose.landed) {
    drawTape(painter, D2D1::Point2F(-20.0f, -34.0f), D2D1::Point2F(-36.0f, -30.0f), D2D1::Point2F(-40.0f, 0.0f),
      D2D1::Point2F(-27.0f, 1.0f));
    drawTape(painter, D2D1::Point2F(20.0f, -34.0f), D2D1::Point2F(36.0f, -28.0f), D2D1::Point2F(42.0f, 0.0f),
      D2D1::Point2F(30.0f, 1.0f));
  } else {
    drawWing(painter, D2D1::Point2F(-5.0f, -35.0f), -50.0f + 26.0f * pose.flap, 22.0f, 7.0f);
    drawWing(painter, D2D1::Point2F(-5.0f, -35.0f), -18.0f + 26.0f * pose.flap, 25.0f, 8.0f);
    painter.line({D2D1::Point2F(-6.0f, 0.0f), D2D1::Point2F(-6.0f, -5.0f)}, outlineColor, 2.6f);
    painter.line({D2D1::Point2F(5.0f, 0.0f), D2D1::Point2F(5.0f, -5.0f)}, outlineColor, 2.6f);
  }
  painter.polygon({D2D1::Point2F(-15.0f, -4.5f), D2D1::Point2F(15.0f, -4.5f), D2D1::Point2F(18.0f, -9.5f),
    D2D1::Point2F(-18.0f, -9.5f)}, shellColor, 2.4f);
  painter.box(-24.0f, -35.5f, 24.0f, -9.5f, 6.0f, shellColor, 2.8f);
  painter.rectangle(-22.6f, -28.0f, 22.6f, -18.0f, shadeColor);
  drawReel(painter, D2D1::Point2F(-11.0f, -23.0f), reelRadius(1.0f - pose.used), pose.spin);
  drawReel(painter, D2D1::Point2F(11.0f, -23.0f), reelRadius(pose.used), pose.spin);
  painter.polygon({D2D1::Point2F(25.4f, -26.0f), D2D1::Point2F(31.0f, -26.0f), D2D1::Point2F(31.0f, -20.0f),
    D2D1::Point2F(25.4f, -20.0f)}, pencilColor, 1.6f);
  painter.polygon({D2D1::Point2F(31.0f, -26.0f), D2D1::Point2F(37.5f, -23.0f), D2D1::Point2F(31.0f, -20.0f)}, woodColor, 1.6f);
  painter.polygon({D2D1::Point2F(35.3f, -24.0f), D2D1::Point2F(37.5f, -23.0f), D2D1::Point2F(35.3f, -22.0f)}, outlineColor, 0.0f);
}

void drawVoicePill(Painter& painter, const Lettering& lettering, const Frame& frame, const D2D1::Matrix3x2F& head) {
  const VoicePet& bird = frame.pets.voice;
  const D2D1_POINT_2F anchor = (birdMatrix(birdPose(frame)) * head).TransformPoint(D2D1::Point2F(44.0f, -23.0f));
  drawLabelPill(painter, lettering, {PillPart{L"Voice ", bird.used, inkOf(bird.used, bird.band)}}, anchor, PillSide::rightOf, false,
    bird.pill);
}

// A free reset is a wrapped present sized for whoever gets it: a big box on the floor under Galena, a small flat one
// beside the cat, and a slim one beside the bird, which alone moves with the head.
constexpr std::array<Parcel, giftCount> parcels = {{
  {200.0f, 426.0f, 46.0f, 30.0f, 10.0f, 9.0f, 15.0f, 3.6f},
  {318.0f, 426.0f, 32.0f, 12.0f, 7.0f, 6.0f, 10.0f, 3.2f},
  {80.0f, 51.0f, 15.0f, 18.0f, 6.0f, 4.0f, 7.5f, 2.6f}}};

float parcelHeight(const Parcel& parcel) {
  return parcel.boxHeight + parcel.lidHeight;
}

float giftTop(const Frame& frame, std::size_t index) {
  const int stacked = std::min(frame.offers.gifts[index].count, tallestStack);
  return -static_cast<float>(stacked) * parcelHeight(parcels[index]) - parcels[index].bow;
}

D2D1::Matrix3x2F giftPlacement(const Frame& frame, float scale, std::size_t index) {
  return D2D1::Matrix3x2F::Translation(parcels[index].x, parcels[index].floorY)
    * (index == voiceGift ? headPlacement(frame, scale) : groundMatrix(scale));
}

void drawParcelPart(Painter& painter, const Parcel& parcel, float halfWidth, float height, const D2D1_COLOR_F& paper,
    const D2D1_COLOR_F& ribbon) {
  painter.roundedFill(-halfWidth, -height, halfWidth, 0.0f, 2.5f, paper);
  painter.rectangle(-parcel.ribbonWidth / 2.0f, -height, parcel.ribbonWidth / 2.0f, 0.0f, ribbon);
  painter.outline(-halfWidth, -height, halfWidth, 0.0f, 2.5f, parcel.edge);
}

void drawParcelBox(Painter& painter, const Parcel& parcel, const D2D1_COLOR_F& ribbon) {
  drawParcelPart(painter, parcel, parcel.width / 2.0f, parcel.boxHeight, shadeColor, ribbon);
}

void drawParcelLid(Painter& painter, const Parcel& parcel, const D2D1_COLOR_F& ribbon) {
  drawParcelPart(painter, parcel, parcel.width / 2.0f + lidOverhang, parcel.lidHeight, shellColor, ribbon);
}

void drawBow(Painter& painter, const Parcel& parcel, const D2D1_COLOR_F& ribbon) {
  const auto at = [&parcel](float x, float y) { return D2D1::Point2F(x * parcel.bow, y * parcel.bow - parcel.lidHeight); };
  for (const float side : {-1.0f, 1.0f}) {
    painter.loop(at(0.0f, 0.0f), {Bezier{at(side * 0.15f, -0.75f), at(side * 0.85f, -1.2f), at(side * 1.1f, -0.75f)},
      Bezier{at(side * 1.3f, -0.35f), at(side * 0.8f, 0.0f), at(0.0f, 0.0f)}}, ribbon, parcel.edge * 0.8f);
  }
  painter.ellipse(at(0.0f, -0.12f), parcel.bow * 0.34f, parcel.bow * 0.3f, outlineColor);
  painter.ellipse(at(0.0f, -0.12f), parcel.bow * 0.18f, parcel.bow * 0.14f, ribbon);
}

// The present being used: its lid goes up and off, a blue light rises out of the box, and all of it fades.
void drawOpening(ID2D1RenderTarget* target, Painter& painter, const Parcel& parcel, float seconds, const D2D1::Matrix3x2F& place) {
  const float progress = std::min(1.0f, seconds / openingSeconds);
  const float rise = 1.0f - (1.0f - progress) * (1.0f - progress);
  target->SetTransform(place);
  painter.fadeTo(std::min(1.0f, 2.5f * (1.0f - progress)));
  const D2D1_POINT_2F light = D2D1::Point2F(0.0f, -parcel.boxHeight - parcel.width * 0.7f * rise);
  painter.glow(light, parcel.width * 0.12f, parcel.width * 0.16f, glowGain, calmLight, 1.0f);
  painter.ellipse(light, parcel.width * 0.11f, parcel.width * 0.11f, outlineColor);
  painter.shine(light, parcel.width * 0.08f, mixed(calmLight, white, 0.7f), calmLight, 1.0f);
  drawParcelBox(painter, parcel, calmLight);
  target->SetTransform(D2D1::Matrix3x2F::Rotation(55.0f * rise)
    * D2D1::Matrix3x2F::Translation(parcel.width * 0.9f * rise, -parcel.boxHeight - parcel.width * 0.8f * rise) * place);
  drawParcelLid(painter, parcel, calmLight);
  drawBow(painter, parcel, calmLight);
  painter.unclip();
}

// Presents stand in a stack, the one to use first on top and the only one with a bow. On its last day a present's ribbon
// is amber, and the top one's lid sits askew.
void drawGift(ID2D1RenderTarget* target, Painter& painter, const Frame& frame, float scale, std::size_t index) {
  const GiftStack& gift = frame.offers.gifts[index];
  if (gift.count == 0 && !gift.opening) {
    return;
  }
  const Parcel& parcel = parcels[index];
  const D2D1::Matrix3x2F floor = giftPlacement(frame, scale, index);
  const int stacked = std::min(gift.count, tallestStack);
  if (index != voiceGift) {
    target->SetTransform(floor);
    painter.ellipse(D2D1::Point2F(0.0f, 0.0f), parcel.width * 0.62f, 3.6f, shadowColor, 0.14f);
  }
  for (int below = 0; below < stacked; ++below) {
    const int order = stacked - 1 - below;
    const bool top = order == 0;
    const bool lastDay = order < gift.lastDayCount;
    const D2D1_COLOR_F& ribbon = lastDay ? amberLight : calmLight;
    float lift = 0.0f;
    if (top && gift.arriving) {
      const float progress = std::min(1.0f, *gift.arriving / arrivalSeconds);
      lift = 40.0f * (1.0f - progress) * (1.0f - progress) * std::abs(std::cos(progress * 2.5f * pi));
    }
    const D2D1::Matrix3x2F place = D2D1::Matrix3x2F::Translation(below % 2 == 0 ? 0.0f : parcel.width * 0.08f,
      -static_cast<float>(below) * parcelHeight(parcel) - lift) * floor;
    target->SetTransform(place);
    drawParcelBox(painter, parcel, ribbon);
    target->SetTransform(D2D1::Matrix3x2F::Rotation(top && lastDay ? -9.0f : 0.0f, D2D1::Point2F(-parcel.width / 2.0f - lidOverhang, 0.0f))
      * D2D1::Matrix3x2F::Translation(0.0f, -parcel.boxHeight) * place);
    drawParcelLid(painter, parcel, ribbon);
    if (top) {
      drawBow(painter, parcel, ribbon);
    }
  }
  if (gift.opening) {
    drawOpening(target, painter, parcel, *gift.opening,
      D2D1::Matrix3x2F::Translation(0.0f, -static_cast<float>(stacked) * parcelHeight(parcel)) * floor);
  }
}

void drawGiftPill(Painter& painter, const Lettering& lettering, const Frame& frame, std::size_t index) {
  const GiftStack& gift = frame.offers.gifts[index];
  if (gift.count == 0 || gift.pill <= 0.0f) {
    return;
  }
  const D2D1_POINT_2F above = D2D1::Point2F(parcels[index].x, parcels[index].floorY + giftTop(frame, index) - 18.0f);
  const D2D1_POINT_2F anchor = index == voiceGift
    ? (headTransform(frame) * D2D1::Matrix3x2F::Translation(0.0f, -frame.hopHeight)).TransformPoint(above) : above;
  drawWordsPill(painter, lettering, gift.words, {}, anchor, PillSide::centredOn, false, gift.pill);
}

// The string hangs in swags along the inside of the face's top edge, a bulb at the foot of each.
void drawChristmasLights(Painter& painter, const Frame& frame) {
  const std::array<D2D1_COLOR_F, 4> bulbColors = {amberLight, boostGreen, redLight, calmLight};
  for (std::size_t index = 0; index + 1 < bulbLinePins.size(); ++index) {
    const float left = bulbLinePins[index];
    const float right = bulbLinePins[index + 1];
    const float third = (right - left) / 3.0f;
    painter.curve(D2D1::Point2F(left, bulbLineY), D2D1::Point2F(left + third, bulbLineY + 11.0f),
      D2D1::Point2F(right - third, bulbLineY + 11.0f), D2D1::Point2F(right, bulbLineY), outlineColor, 2.2f);
  }
  for (std::size_t index = 0; index + 1 < bulbLinePins.size(); ++index) {
    const D2D1_POINT_2F bulb = D2D1::Point2F((bulbLinePins[index] + bulbLinePins[index + 1]) / 2.0f, bulbLineY + bulbDrop);
    const D2D1_COLOR_F& color = bulbColors[index % bulbColors.size()];
    const float wave = frame.offers.boost->twinkles ? std::sin(frame.seconds * 1.6f + static_cast<float>(index) * 2.1f) : 0.0f;
    const float brightness = 0.8f + 0.2f * wave;
    painter.glow(bulb, 5.0f, 4.5f, 1.1f * brightness, color, 1.0f);
    painter.rectangle(bulb.x - 2.4f, bulb.y - 8.5f, bulb.x + 2.4f, bulb.y - 4.0f, outlineColor);
    painter.ellipse(bulb, 5.5f, 6.9f, outlineColor);
    painter.ellipse(bulb, 3.7f, 5.1f, mixed(color, white, 0.25f * brightness));
  }
}

void drawBoostCircle(ID2D1RenderTarget* target, Painter& painter, const Lettering& lettering, const Frame& frame,
    const D2D1::Matrix3x2F& headWorld) {
  const D2D1_POINT_2F center = D2D1::Point2F(boostX, boostY);
  painter.ellipse(center, boostRadius, boostRadius, outlineColor);
  painter.ellipse(center, boostRadius - 2.8f, boostRadius - 2.8f, boostGreen);
  const std::wstring& factor = frame.offers.boost->factor;
  const float size = factor.size() <= 2 ? 0.9f : 0.6f;
  target->SetTransform(D2D1::Matrix3x2F::Scale(size, size, center) * headWorld);
  painter.text(factor, D2D1::RectF(boostX - 40.0f, boostY - 17.0f, boostX + 40.0f, boostY + 15.0f), lettering.number, outlineColor, 1.0f);
  target->SetTransform(headWorld);
}

void drawBoostSign(ID2D1RenderTarget* target, Painter& painter, const Lettering& lettering, const Frame& frame,
    const D2D1::Matrix3x2F& headWorld) {
  switch (frame.offers.boost->skin) {
    case BoostSkin::christmasLights:
      drawChristmasLights(painter, frame);
      return;
    case BoostSkin::circle:
      drawBoostCircle(target, painter, lettering, frame, headWorld);
      return;
  }
}

void drawBoostPill(Painter& painter, const Lettering& lettering, const Frame& frame, const D2D1::Matrix3x2F& head) {
  const BoostSign& sign = *frame.offers.boost;
  const bool circle = sign.skin == BoostSkin::circle;
  const D2D1_POINT_2F anchor = circle ? D2D1::Point2F(boostX + boostRadius + 6.0f, boostY) : D2D1::Point2F(250.0f, 30.0f);
  drawWordsPill(painter, lettering, sign.words, {}, head.TransformPoint(anchor), circle ? PillSide::rightOf : PillSide::centredOn, false,
    sign.pill);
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

bool onCodexPet(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint) {
  if (!catShown(frame.pets.codex)) {
    return false;
  }
  D2D1::Matrix3x2F toCat = catMatrix(catPlace(frame.pets.codex)) * groundMatrix(scale);
  if (!toCat.Invert()) {
    return false;
  }
  const D2D1_POINT_2F local = toCat.TransformPoint(canvasPoint);
  const CatShape shape = catShape(frame);
  const float apartX = local.x - shape.antenna[3].x;
  const float apartY = local.y - shape.antenna[3].y;
  return (std::abs(local.x) <= catHalfWidth + 5.0f && local.y >= shape.top - 12.0f && local.y <= 4.0f)
    || apartX * apartX + apartY * apartY <= 121.0f;
}

bool onVoicePet(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint) {
  if (!frame.pets.voice.used) {
    return false;
  }
  D2D1::Matrix3x2F toBird = birdMatrix(birdPose(frame)) * headPlacement(frame, scale);
  if (!toBird.Invert()) {
    return false;
  }
  const D2D1_POINT_2F local = toBird.TransformPoint(canvasPoint);
  return local.x >= -27.0f && local.x <= 39.0f && local.y >= -45.0f && local.y <= 2.0f;
}

bool onGift(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint, std::size_t gift) {
  D2D1::Matrix3x2F toGift = giftPlacement(frame, scale, gift);
  if (frame.offers.gifts[gift].count == 0 || !toGift.Invert()) {
    return false;
  }
  const D2D1_POINT_2F local = toGift.TransformPoint(canvasPoint);
  return std::abs(local.x) <= parcels[gift].width / 2.0f + lidOverhang + 2.0f && local.y >= giftTop(frame, gift) && local.y <= 2.0f;
}

bool onBoostSign(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint) {
  D2D1::Matrix3x2F toHead = headPlacement(frame, scale);
  if (!frame.offers.boost || !toHead.Invert()) {
    return false;
  }
  const D2D1_POINT_2F onHead = toHead.TransformPoint(canvasPoint);
  if (frame.offers.boost->skin == BoostSkin::circle) {
    return std::hypot(onHead.x - boostX, onHead.y - boostY) <= boostRadius;
  }
  return onHead.x >= faceLeft && onHead.x <= 322.0f && onHead.y >= bulbLineY - 10.0f && onHead.y <= bulbLineY + bulbDrop + 10.0f;
}

bool onLetter(const Frame& frame, float scale, D2D1_POINT_2F canvasPoint) {
  D2D1::Matrix3x2F toHead = headPlacement(frame, scale);
  if (!frame.question || !toHead.Invert()) {
    return false;
  }
  const D2D1_POINT_2F onHead = toHead.TransformPoint(canvasPoint);
  return std::abs(onHead.x - letterX) <= letterHalfWidth + 6.0f && onHead.y >= slotY - letterHeight - 8.0f && onHead.y <= slotY + 5.0f;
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
  const auto ground = groundMatrix(scale);
  const auto world = D2D1::Matrix3x2F::Translation(0.0f, -frame.hopHeight) * ground;
  const auto head = headTransform(frame);

  target->SetTransform(ground);
  const float shadowSize = 1.0f - frame.hopHeight / 110.0f;
  painter.ellipse(D2D1::Point2F(200.0f, 424.0f), 150.0f * shadowSize, 9.0f * shadowSize, shadowColor, 0.16f);

  target->SetTransform(world);
  drawLegs(painter, head, frame);
  drawGift(target, painter, frame, scale, claudeGift);
  drawGift(target, painter, frame, scale, codexGift);
  if (catShown(frame.pets.codex)) {
    drawCodexPet(target, painter, lettering, frame, ground);
  }

  target->SetTransform(head * world);
  // The window takes the pointer only where something is drawn, so the knob's reach is painted all but invisibly.
  painter.ellipse(D2D1::Point2F(knobX, knobY), knobReach, knobReach, shadowColor, 2.0f / 255.0f);
  painter.box(78.0f, 244.0f, 322.0f, 276.0f, 13.0f, shellColor, 8.0f);
  painter.box(292.0f, 80.0f, 356.0f, 240.0f, 24.0f, shadeColor, 8.0f);
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    drawUsageLight(painter, frame.usage[index], D2D1::Point2F(ledX, ledYs[index]));
  }
  painter.box(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f, shellColor, 10.0f);
  // The mouth's glow is wider than the face's edge; it stays inside the face.
  painter.clipTo(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f);
  drawMouth(painter, frame);
  painter.unclip();
  painter.outline(faceLeft, 56.0f, 322.0f, 252.0f, 32.0f, 10.0f);
  if (frame.offers.boost) {
    drawBoostSign(target, painter, lettering, frame, head * world);
  }
  drawEye(painter, frame);
  drawKnob(painter, frame);
  if (frame.question) {
    drawLetter(painter);
  }
  drawGift(target, painter, frame, scale, voiceGift);
  if (frame.pets.voice.used) {
    drawVoicePet(target, painter, frame, head * world);
  }

  target->SetTransform(world);
  if (frame.knobShown > 0.0f) {
    drawVolumeNumber(painter, lettering.number, frame, head.TransformPoint(D2D1::Point2F(knobX, knobY)));
  }
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    if (frame.usage[index].pill > 0.0f) {
      const UsageLight& usage = frame.usage[index];
      const D2D1_POINT_2F led = head.TransformPoint(D2D1::Point2F(ledX, ledYs[index]));
      drawLabelPill(painter, lettering, {PillPart{ledLabels[index], usage.percent, inkOf(usage.percent, usage.band)}},
        D2D1::Point2F(led.x + 21.0f, led.y), PillSide::rightOf, usage.pinned, usage.pill);
    }
  }
  if (frame.pets.voice.used && frame.pets.voice.pill > 0.0f) {
    drawVoicePill(painter, lettering, frame, head);
  }
  if (frame.offers.boost && frame.offers.boost->pill > 0.0f) {
    drawBoostPill(painter, lettering, frame, head);
  }
  target->SetTransform(ground);
  if (catShown(frame.pets.codex) && frame.pets.codex.pill > 0.0f) {
    drawCodexPill(painter, lettering, frame);
  }
  for (std::size_t index = 0; index < giftCount; ++index) {
    drawGiftPill(painter, lettering, frame, index);
  }
  target->SetTransform(D2D1::Matrix3x2F::Identity());
}
