#include "surface.h"

#include "failure.h"

using Microsoft::WRL::ComPtr;

LetteringFormats::LetteringFormats() {
  check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(writing.GetAddressOf())),
    "create the text factory");
  check(writing->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
    DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-us", &numberFormat), "create the number's text format");
  check(numberFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER), "centre the number");
  check(numberFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "centre the number");
  check(writing->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL,
    DWRITE_FONT_STRETCH_NORMAL, 15.0f, L"en-us", &labelFormat), "create the label's text format");
  check(labelFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "centre the label");
}

Lettering LetteringFormats::lettering() const {
  return Lettering{writing.Get(), numberFormat.Get(), labelFormat.Get()};
}

Surface::Surface(int pixelWidth, int pixelHeight) : width(pixelWidth), height(pixelHeight) {
  check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging)),
    "create the imaging factory");
  check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "create the drawing factory");
  check(imaging->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height), GUID_WICPixelFormat32bppPBGRA,
    WICBitmapCacheOnLoad, &bitmap), "create the frame bitmap");
  const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
  check(factory->CreateWicBitmapRenderTarget(bitmap.Get(), properties, &target), "create the render target");
}

void Surface::draw(const Frame& frame, float scale) {
  target->BeginDraw();
  target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
  drawCharacter(factory.Get(), target.Get(), formats.lettering(), frame, scale);
  check(target->EndDraw(), "draw the frame");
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
