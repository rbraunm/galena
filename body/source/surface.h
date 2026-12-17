#pragma once

#include <string>

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "character.h"
#include "pose.h"

// The text formats every picture of Galena writes with.
struct LetteringFormats {
  LetteringFormats();
  Lettering lettering() const;

  Microsoft::WRL::ComPtr<IDWriteFactory> writing;
  Microsoft::WRL::ComPtr<IDWriteTextFormat> numberFormat;
  Microsoft::WRL::ComPtr<IDWriteTextFormat> labelFormat;
};

// A still picture drawn in software, for --render.
class Surface {
 public:
  Surface(int pixelWidth, int pixelHeight);
  Surface(const Surface&) = delete;
  Surface& operator=(const Surface&) = delete;

  void draw(const Frame& frame, float scale);
  void savePNG(const std::wstring& path);

 private:
  int width;
  int height;
  Microsoft::WRL::ComPtr<IWICImagingFactory> imaging;
  Microsoft::WRL::ComPtr<ID2D1Factory> factory;
  Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
  Microsoft::WRL::ComPtr<ID2D1RenderTarget> target;
  LetteringFormats formats;
};
