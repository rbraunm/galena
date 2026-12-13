#pragma once

#include <optional>

#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include "pose.h"
#include "surface.h"

// Galena on the desktop: each frame drawn on the GPU into a swap chain that DirectComposition shows with its
// transparency, presented on the monitor's refresh.
class Screen {
 public:
  Screen(HWND shownWindow, int pixelWidth, int pixelHeight);
  ~Screen();
  Screen(const Screen&) = delete;
  Screen& operator=(const Screen&) = delete;

  // Signalled when the swap chain will take the next frame.
  HANDLE frameReady() const;
  // Draws and presents the frame; a probe, a pixel of the window, is read back for probedOpaque.
  void present(const Frame& frame, float scale, std::optional<POINT> probe);
  // Whether the last probed pixel is drawn on, once its reading has come back.
  std::optional<bool> probedOpaque();

 private:
  void create();
  void release();

  HWND window;
  int width;
  int height;
  LetteringFormats formats;
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
  Microsoft::WRL::ComPtr<IDXGISwapChain2> swapChain;
  HANDLE waitable = nullptr;
  Microsoft::WRL::ComPtr<ID2D1Factory1> factory;
  Microsoft::WRL::ComPtr<ID2D1Device> drawingDevice;
  Microsoft::WRL::ComPtr<ID2D1DeviceContext> target;
  Microsoft::WRL::ComPtr<ID2D1Bitmap1> backBuffer;
  Microsoft::WRL::ComPtr<IDCompositionDevice> composition;
  Microsoft::WRL::ComPtr<IDCompositionTarget> compositionTarget;
  Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> probeTexture;
  bool probePending = false;
};
