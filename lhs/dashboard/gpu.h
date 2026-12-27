// LighthouseSync dashboard: draws Dear ImGui's frames and the room in 3D on the graphics card, with the Direct3D 11 that
// every Windows has. The headset's panel draws its own page on the CPU (swr.h).
#pragma once
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#undef small  // rpcndr.h (via d3d11.h): "#define small char"

#include <map>
#include <vector>

#include "room3d.h"

struct ImDrawData;
struct ImTextureData;

namespace lhs {

template <class T>
using Com = Microsoft::WRL::ComPtr<T>;

class Gpu {
 public:
  // on: the graphics card to use, or null for Windows' choice. soft: the CPU does its work, for PCs without one and for
  // tests. False: it can't
  bool Start(IDXGIAdapter *on = nullptr, bool soft = false);
  void Stop();
  bool Ready() const { return dev_ && dev_->GetDeviceRemovedReason() == S_OK; }  // not after its driver crashed or was updated
  bool Is(IDXGIAdapter *a) const;  // whether it's this one
  ID3D11Device *Device() const { return dev_.Get(); }
  ID3D11DeviceContext *Context() const { return ctx_.Get(); }

  // A page. Its pictures (ImTextureID) are room::Picture
  void Draw(ImDrawData *dd, ID3D11RenderTargetView *to, int w, int h, uint32_t clear);
  // the same into an image, for previews and tests
  bool Draw(ImDrawData *dd, swr::Image &img, uint32_t clear);
  // only the room, for tests
  bool Draw(const room::Picture &p, swr::Image &img);
  // nothing is on screen: gives back the memory the room takes
  void Rest() { rooms_.clear(); }

  int rooms = 0, calls = 0;  // how many rooms were drawn, and with how many draws

 private:
  struct Buffer {
    Com<ID3D11Buffer> b;
    UINT size = 0;
  };
  struct Shape {
    Com<ID3D11Buffer> v, idx;
    UINT n = 0;
    Com<ID3D11ShaderResourceView> skin;
  };
  struct RoomTarget {
    int w = 0, h = 0, used = 0;
    Com<ID3D11Texture2D> color, depth, done;  // done: with its samples put together
    Com<ID3D11RenderTargetView> to;
    Com<ID3D11DepthStencilView> deep;
    Com<ID3D11ShaderResourceView> view;
  };
  struct Item {
    float v[8][4];
  };
  bool Fill(Buffer &b, UINT kind, const void *data, size_t n);
  bool MakePage();
  bool MakeRoom();
  void Texture(ImTextureData *t);
  Shape *ShapeOf(const room::MeshPtr &m);
  ID3D11ShaderResourceView *Room(const room::Picture &p);
  bool ReadBack(ID3D11Texture2D *from, swr::Image &img);

  Com<ID3D11Device> dev_;
  Com<ID3D11DeviceContext> ctx_;
  Com<ID3D11VertexShader> page_vs_, whole_vs_, light_vs_, spot_vs_, line_vs_, body_vs_;
  Com<ID3D11PixelShader> page_ps_, room_ps_, floor_ps_, light_ps_, shadow_ps_, ring_ps_, line_ps_, body_ps_;
  Com<ID3D11InputLayout> page_in_, item_in_, body_in_;
  Com<ID3D11SamplerState> soft_, around_;
  Com<ID3D11BlendState> over_, solid_, unseen_;
  Com<ID3D11RasterizerState> cut_, whole_;
  Com<ID3D11DepthStencilState> flat_, deep_, behind_, same_;
  Buffer vtx_, idx_, page_cb_, room_cb_, items_;
  std::map<ImTextureData *, std::pair<Com<ID3D11Texture2D>, Com<ID3D11ShaderResourceView>>> textures_;
  std::map<room::MeshPtr, Shape> shapes_;
  std::map<const room::Picture *, RoomTarget> rooms_;
  int frame_ = 0;
};

// a window's picture
class Screen {
 public:
  bool Start(const Gpu &gpu, HWND hwnd, int w, int h);
  void Stop(const Gpu &gpu);
  bool Size(int w, int h);
  ID3D11RenderTargetView *Target() const { return to_.Get(); }
  void Show() { chain_->Present(0, 0); }

 private:
  bool Aim();
  Com<ID3D11Device> dev_;
  Com<IDXGISwapChain1> chain_;
  Com<ID3D11RenderTargetView> to_;
};

}  // namespace lhs
