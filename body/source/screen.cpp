#include "screen.h"

#include "character.h"
#include "failure.h"

using Microsoft::WRL::ComPtr;

Screen::Screen(HWND shownWindow, int pixelWidth, int pixelHeight) : window(shownWindow), width(pixelWidth), height(pixelHeight) {
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  maskDC = CreateCompatibleDC(nullptr);
  if (maskDC == nullptr) {
    throw windowsFailure("create the mask's drawing context");
  }
  void* pixels = nullptr;
  mask = CreateDIBSection(maskDC, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  if (mask == nullptr) {
    throw windowsFailure("create the mask");
  }
  maskPixels = static_cast<BYTE*>(pixels);
  replaced = SelectObject(maskDC, mask);
  create();
}

Screen::~Screen() {
  release();
  if (replaced != nullptr) {
    SelectObject(maskDC, replaced);
  }
  DeleteObject(mask);
  DeleteDC(maskDC);
}

void Screen::create() {
  check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
    &device, nullptr, &context), "create the graphics device");
  ComPtr<IDXGIDevice> graphics;
  check(device.As(&graphics), "reach the graphics device");
  ComPtr<IDXGIFactory2> graphicsFactory;
  check(CreateDXGIFactory2(0, IID_PPV_ARGS(&graphicsFactory)), "create the graphics factory");
  DXGI_SWAP_CHAIN_DESC1 description{};
  description.Width = static_cast<UINT>(width);
  description.Height = static_cast<UINT>(height);
  description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  description.SampleDesc.Count = 1;
  description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  description.BufferCount = 2;
  description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
  description.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
  description.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
  ComPtr<IDXGISwapChain1> created;
  check(graphicsFactory->CreateSwapChainForComposition(device.Get(), &description, nullptr, &created), "create the swap chain");
  check(created.As(&swapChain), "reach the swap chain");
  check(swapChain->SetMaximumFrameLatency(1), "hold the swap chain to one frame ahead");
  waitable = swapChain->GetFrameLatencyWaitableObject();

  const D2D1_FACTORY_OPTIONS options{};
  check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options,
    reinterpret_cast<void**>(factory.ReleaseAndGetAddressOf())), "create the drawing factory");
  check(factory->CreateDevice(graphics.Get(), &drawingDevice), "create the drawing device");
  check(drawingDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &target), "create the drawing context");
  ComPtr<IDXGISurface> buffer;
  check(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer)), "reach the back buffer");
  const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
  check(target->CreateBitmapFromDxgiSurface(buffer.Get(), &properties, &backBuffer), "draw into the back buffer");
  target->SetTarget(backBuffer.Get());

  check(DCompositionCreateDevice(graphics.Get(), IID_PPV_ARGS(&composition)), "create the composition device");
  check(composition->CreateTargetForHwnd(window, TRUE, &compositionTarget), "compose into the window");
  check(composition->CreateVisual(&visual), "create the visual");
  check(visual->SetContent(swapChain.Get()), "show the swap chain");
  check(compositionTarget->SetRoot(visual.Get()), "place the visual");
  check(composition->Commit(), "commit the composition");

  D3D11_TEXTURE2D_DESC copy{};
  copy.Width = static_cast<UINT>(width);
  copy.Height = static_cast<UINT>(height);
  copy.MipLevels = 1;
  copy.ArraySize = 1;
  copy.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  copy.SampleDesc.Count = 1;
  copy.Usage = D3D11_USAGE_STAGING;
  copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  check(device->CreateTexture2D(&copy, nullptr, &readback), "create the readback");
  readbackPending = false;
}

void Screen::release() {
  if (waitable != nullptr) {
    CloseHandle(waitable);
    waitable = nullptr;
  }
  readback.Reset();
  visual.Reset();
  compositionTarget.Reset();
  composition.Reset();
  backBuffer.Reset();
  target.Reset();
  drawingDevice.Reset();
  factory.Reset();
  swapChain.Reset();
  context.Reset();
  device.Reset();
}

HANDLE Screen::frameReady() const {
  return waitable;
}

// Each drawn pixel of the last frame becomes black at 1/255 in the layered window under the picture.
void Screen::layMask(POINT position) {
  if (readbackPending) {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read the frame back");
    for (int row = 0; row < height; ++row) {
      const BYTE* source = static_cast<const BYTE*>(mapped.pData) + static_cast<size_t>(row) * mapped.RowPitch;
      BYTE* maskRow = maskPixels + static_cast<size_t>(row) * static_cast<size_t>(width) * 4;
      for (int column = 0; column < width; ++column) {
        maskRow[column * 4 + 3] = source[column * 4 + 3] != 0 ? 1 : 0;
      }
    }
    context->Unmap(readback.Get(), 0);
    readbackPending = false;
  }
  SIZE size{width, height};
  POINT origin{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  if (!UpdateLayeredWindow(window, nullptr, &position, &size, maskDC, &origin, 0, &blend, ULW_ALPHA)) {
    throw windowsFailure("lay the window's mask");
  }
}

void Screen::present(const Frame& frame, float scale, POINT position) {
  layMask(position);
  target->BeginDraw();
  target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
  drawCharacter(factory.Get(), target.Get(), formats.lettering(), frame, scale);
  const HRESULT drawn = target->EndDraw();
  // A lost device (a driver update or reset) is a known passing failure: the device is made again.
  if (drawn == D2DERR_RECREATE_TARGET) {
    release();
    create();
    return;
  }
  check(drawn, "draw the frame");
  ComPtr<ID3D11Resource> buffer;
  check(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer)), "reach the back buffer");
  context->CopyResource(readback.Get(), buffer.Get());
  readbackPending = true;
  const HRESULT shown = swapChain->Present(1, 0);
  if (shown == DXGI_ERROR_DEVICE_REMOVED || shown == DXGI_ERROR_DEVICE_RESET) {
    release();
    create();
    return;
  }
  check(shown, "show the frame");
}
