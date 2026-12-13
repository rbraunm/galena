#include "screen.h"

#include "character.h"
#include "failure.h"

using Microsoft::WRL::ComPtr;

Screen::Screen(HWND shownWindow, int pixelWidth, int pixelHeight) : window(shownWindow), width(pixelWidth), height(pixelHeight) {
  create();
}

Screen::~Screen() {
  release();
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

  D3D11_TEXTURE2D_DESC probe{};
  probe.Width = 1;
  probe.Height = 1;
  probe.MipLevels = 1;
  probe.ArraySize = 1;
  probe.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  probe.SampleDesc.Count = 1;
  probe.Usage = D3D11_USAGE_STAGING;
  probe.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  check(device->CreateTexture2D(&probe, nullptr, &probeTexture), "create the probe");
  probePending = false;
}

void Screen::release() {
  if (waitable != nullptr) {
    CloseHandle(waitable);
    waitable = nullptr;
  }
  probeTexture.Reset();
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

void Screen::present(const Frame& frame, float scale, std::optional<POINT> probe) {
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
  if (probe && probe->x >= 0 && probe->y >= 0 && probe->x < width && probe->y < height) {
    ComPtr<ID3D11Resource> buffer;
    check(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer)), "reach the back buffer");
    const D3D11_BOX pixel{static_cast<UINT>(probe->x), static_cast<UINT>(probe->y), 0, static_cast<UINT>(probe->x) + 1,
      static_cast<UINT>(probe->y) + 1, 1};
    context->CopySubresourceRegion(probeTexture.Get(), 0, 0, 0, 0, buffer.Get(), 0, &pixel);
    probePending = true;
  }
  const HRESULT shown = swapChain->Present(1, 0);
  if (shown == DXGI_ERROR_DEVICE_REMOVED || shown == DXGI_ERROR_DEVICE_RESET) {
    release();
    create();
    return;
  }
  check(shown, "show the frame");
}

std::optional<bool> Screen::probedOpaque() {
  if (!probePending) {
    return std::nullopt;
  }
  D3D11_MAPPED_SUBRESOURCE mapped{};
  const HRESULT result = context->Map(probeTexture.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
  if (result == DXGI_ERROR_WAS_STILL_DRAWING) {
    return std::nullopt;
  }
  check(result, "read the probe");
  const bool opaque = static_cast<const BYTE*>(mapped.pData)[3] != 0;
  context->Unmap(probeTexture.Get(), 0);
  probePending = false;
  return opaque;
}
