#include "surface.h"

#include <cstring>

#include "character.h"
#include "failure.h"

using Microsoft::WRL::ComPtr;

Surface::Surface(int pixelWidth, int pixelHeight) : width(pixelWidth), height(pixelHeight) {
  check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging)),
    "create the imaging factory");
  check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "create the drawing factory");
  check(imaging->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height), GUID_WICPixelFormat32bppPBGRA,
    WICBitmapCacheOnLoad, &bitmap), "create the frame bitmap");
  const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
  check(factory->CreateWicBitmapRenderTarget(bitmap.Get(), properties, &target), "create the render target");
  check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(writing.GetAddressOf())),
    "create the text factory");
  check(writing->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
    DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-us", &numberFormat), "create the number's text format");
  check(numberFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER), "centre the number");
  check(numberFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "centre the number");
  check(writing->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL,
    DWRITE_FONT_STRETCH_NORMAL, 15.0f, L"en-us", &labelFormat), "create the label's text format");
  check(labelFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "centre the label");

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  memoryDC = CreateCompatibleDC(nullptr);
  if (memoryDC == nullptr) {
    throw windowsFailure("create the window's drawing context");
  }
  void* pixels = nullptr;
  section = CreateDIBSection(memoryDC, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  if (section == nullptr) {
    throw windowsFailure("create the window's pixels");
  }
  sectionPixels = static_cast<BYTE*>(pixels);
  replaced = SelectObject(memoryDC, section);
}

Surface::~Surface() {
  if (memoryDC != nullptr) {
    if (replaced != nullptr) {
      SelectObject(memoryDC, replaced);
    }
    DeleteDC(memoryDC);
  }
  if (section != nullptr) {
    DeleteObject(section);
  }
}

void Surface::draw(const Frame& frame, float scale) {
  target->BeginDraw();
  target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
  drawCharacter(factory.Get(), target.Get(), Lettering{writing.Get(), numberFormat.Get(), labelFormat.Get()}, frame, scale);
  check(target->EndDraw(), "draw the frame");
}

void Surface::present(HWND window, POINT position) {
  WICRect whole{0, 0, width, height};
  ComPtr<IWICBitmapLock> lock;
  check(bitmap->Lock(&whole, WICBitmapLockRead, &lock), "read the frame");
  UINT stride = 0;
  UINT byteCount = 0;
  BYTE* pixels = nullptr;
  check(lock->GetStride(&stride), "read the frame's stride");
  check(lock->GetDataPointer(&byteCount, &pixels), "read the frame's pixels");
  const size_t rowBytes = static_cast<size_t>(width) * 4;
  for (int row = 0; row < height; ++row) {
    std::memcpy(sectionPixels + static_cast<size_t>(row) * rowBytes, pixels + static_cast<size_t>(row) * stride, rowBytes);
  }
  lock.Reset();

  SIZE size{width, height};
  POINT origin{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  HDC screen = GetDC(nullptr);
  UpdateLayeredWindow(window, screen, &position, &size, memoryDC, &origin, 0, &blend, ULW_ALPHA);
  ReleaseDC(nullptr, screen);
}

void Surface::savePNG(const std::wstring& path) {
  ComPtr<IWICFormatConverter> straight;
  check(imaging->CreateFormatConverter(&straight), "create the PNG converter");
  check(straight->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
    WICBitmapPaletteTypeCustom), "convert the frame for PNG");
  ComPtr<IWICStream> stream;
  check(imaging->CreateStream(&stream), "create the PNG stream");
  check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "open the PNG file");
  ComPtr<IWICBitmapEncoder> encoder;
  check(imaging->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "create the PNG encoder");
  check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "start the PNG encoder");
  ComPtr<IWICBitmapFrameEncode> encoded;
  check(encoder->CreateNewFrame(&encoded, nullptr), "create the PNG frame");
  check(encoded->Initialize(nullptr), "start the PNG frame");
  check(encoded->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)), "size the PNG frame");
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  check(encoded->SetPixelFormat(&format), "set the PNG format");
  check(encoded->WriteSource(straight.Get(), nullptr), "write the PNG pixels");
  check(encoded->Commit(), "finish the PNG frame");
  check(encoder->Commit(), "finish the PNG file");
}
