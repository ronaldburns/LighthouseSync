#include "gpu.h"

#include <d3dcompiler.h>
#include <math.h>
#include <string.h>

#include <algorithm>

#include "gpu_shaders.h"
#include "imgui.h"
#include "theme.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace lhs {

using namespace room;

namespace {

const DXGI_FORMAT kRoomFormat = DXGI_FORMAT_R10G10B10A2_UNORM;
const UINT kLightCorners = 32 * 4 * 6;

struct Color4 {
  float c[4];
  Color4(ImU32 u, float a = 1) : c{(u & 255) / 255.f, (u >> 8 & 255) / 255.f, (u >> 16 & 255) / 255.f, a} {}
};

struct RoomData {
  float eye[4], right[4], up[4], fwd[4], mid[4], area[4][4], size[4], accent[4];
};

void Set(float *to, Vec v, float w) { to[0] = v.x, to[1] = v.y, to[2] = v.z, to[3] = w; }

Com<ID3DBlob> Compile(const char *code, const char *name, const char *kind) {
  Com<ID3DBlob> out, err;
  if (FAILED(D3DCompile(code, strlen(code), nullptr, nullptr, nullptr, name, kind, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err)) && err)
    OutputDebugStringA((const char *)err->GetBufferPointer());
  return out;
}

bool Vs(ID3D11Device *dev, const char *code, const char *name, Com<ID3D11VertexShader> &to, const std::vector<D3D11_INPUT_ELEMENT_DESC> &in = {}, Com<ID3D11InputLayout> *layout = nullptr) {
  const Com<ID3DBlob> b = Compile(code, name, "vs_4_0");
  return b && SUCCEEDED(dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &to)) &&
         (!layout || SUCCEEDED(dev->CreateInputLayout(in.data(), (UINT)in.size(), b->GetBufferPointer(), b->GetBufferSize(), layout->ReleaseAndGetAddressOf())));
}

bool Ps(ID3D11Device *dev, const char *code, const char *name, Com<ID3D11PixelShader> &to) {
  const Com<ID3DBlob> b = Compile(code, name, "ps_4_0");
  return b && SUCCEEDED(dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &to));
}

}  // namespace

bool Gpu::Start(IDXGIAdapter *on, bool soft) {
  Stop();
  const D3D_DRIVER_TYPE kind = soft ? D3D_DRIVER_TYPE_WARP : on ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
  if (FAILED(D3D11CreateDevice(on, kind, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_)) || !MakePage()) {
    Stop();
    return false;
  }
  Com<IDXGIDevice1> dxgi;
  if (SUCCEEDED(dev_.As(&dxgi))) {
    dxgi->SetGPUThreadPriority(-7);  // a game goes first
    dxgi->SetMaximumFrameLatency(1);
  }
  return true;
}

void Gpu::Stop() {
  if (ctx_) ctx_->ClearState(), ctx_->Flush();
  const int r = rooms, c = calls;
  *this = Gpu();
  rooms = r, calls = c;
}

bool Gpu::Is(IDXGIAdapter *a) const {
  Com<IDXGIDevice> dxgi;
  Com<IDXGIAdapter> own;
  DXGI_ADAPTER_DESC x, y;
  return dev_ && a && SUCCEEDED(dev_.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&own)) && SUCCEEDED(own->GetDesc(&x)) && SUCCEEDED(a->GetDesc(&y)) &&
         x.AdapterLuid.LowPart == y.AdapterLuid.LowPart && x.AdapterLuid.HighPart == y.AdapterLuid.HighPart;
}

bool Gpu::Fill(Buffer &b, UINT kind, const void *data, size_t n) {
  if (b.size < n) {
    D3D11_BUFFER_DESC d{};
    d.ByteWidth = (UINT)(kind == D3D11_BIND_CONSTANT_BUFFER ? n : n * 3 / 2 + 4096);
    d.Usage = D3D11_USAGE_DYNAMIC;
    d.BindFlags = kind;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    b.size = 0;
    if (FAILED(dev_->CreateBuffer(&d, nullptr, b.b.ReleaseAndGetAddressOf()))) return false;
    b.size = d.ByteWidth;
  }
  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(ctx_->Map(b.b.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
  memcpy(m.pData, data, n);
  ctx_->Unmap(b.b.Get(), 0);
  return true;
}

// ---------------------------------------------------------------- the page

bool Gpu::MakePage() {
  const std::vector<D3D11_INPUT_ELEMENT_DESC> in = {
      {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ImDrawVert, pos), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ImDrawVert, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(ImDrawVert, col), D3D11_INPUT_PER_VERTEX_DATA, 0}};
  if (!Vs(dev_.Get(), kPageShaders, "PageVs", page_vs_, in, &page_in_) || !Ps(dev_.Get(), kPageShaders, "PagePs", page_ps_) ||
      !Ps(dev_.Get(), kPageShaders, "RoomPs", room_ps_))
    return false;
  D3D11_SAMPLER_DESC s{};
  s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  s.MaxLOD = D3D11_FLOAT32_MAX;
  D3D11_BLEND_DESC b{};
  b.RenderTarget[0] = {TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  D3D11_RASTERIZER_DESC r{};
  r.FillMode = D3D11_FILL_SOLID;
  r.CullMode = D3D11_CULL_NONE;
  r.DepthClipEnable = r.ScissorEnable = TRUE;
  D3D11_DEPTH_STENCIL_DESC d{};
  return SUCCEEDED(dev_->CreateSamplerState(&s, &soft_)) && SUCCEEDED(dev_->CreateBlendState(&b, &over_)) &&
         SUCCEEDED(dev_->CreateRasterizerState(&r, &cut_)) && SUCCEEDED(dev_->CreateDepthStencilState(&d, &flat_));
}

// Dear ImGui's letters. It keeps their pixels, so one this graphics card doesn't have yet can be made any time
void Gpu::Texture(ImTextureData *t) {
  if (t->Status == ImTextureStatus_WantDestroy && t->UnusedFrames > 0) {
    textures_.erase(t);
    t->SetTexID(ImTextureID_Invalid);
    t->SetStatus(ImTextureStatus_Destroyed);
    return;
  }
  if (!t->Pixels || t->BytesPerPixel != 4) return;
  auto have = textures_.find(t);
  if (have != textures_.end() && t->Status == ImTextureStatus_WantUpdates) {
    for (const ImTextureRect &r : t->Updates) {
      const D3D11_BOX box{r.x, r.y, 0, (UINT)(r.x + r.w), (UINT)(r.y + r.h), 1};
      ctx_->UpdateSubresource(have->second.first.Get(), 0, &box, t->GetPixelsAt(r.x, r.y), t->GetPitch(), 0);
    }
  } else if (have == textures_.end() || t->Status == ImTextureStatus_WantCreate) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = t->Width, d.Height = t->Height;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA px{t->Pixels, (UINT)t->GetPitch(), 0};
    auto &to = textures_[t];
    to = {};
    if (SUCCEEDED(dev_->CreateTexture2D(&d, &px, &to.first))) dev_->CreateShaderResourceView(to.first.Get(), nullptr, &to.second);
  }
  if (t->Status == ImTextureStatus_WantCreate) t->SetTexID((ImTextureID)(intptr_t)t);
  if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) t->SetStatus(ImTextureStatus_OK);
}

void Gpu::Draw(ImDrawData *dd, ID3D11RenderTargetView *to, int w, int h, uint32_t clear) {
  if (!dev_ || !to || !dd || !dd->Valid) return;
  frame_++;
  if (dd->Textures)
    for (ImTextureData *t : *dd->Textures) Texture(t);
  // the rooms first: they have targets of their own
  std::map<const Picture *, ID3D11ShaderResourceView *> seen;
  for (const ImDrawList *dl : dd->CmdLists)
    for (const ImDrawCmd &c : dl->CmdBuffer)
      if (!c.UserCallback && !c.TexRef._TexData && c.TexRef._TexID != ImTextureID_Invalid) {
        const Picture *p = (const Picture *)(intptr_t)c.TexRef._TexID;
        if (!seen.count(p)) seen[p] = Room(*p);
      }
  for (auto i = rooms_.begin(); i != rooms_.end();) i = frame_ - i->second.used > 30 ? rooms_.erase(i) : std::next(i);

  static std::vector<ImDrawVert> v;
  static std::vector<ImDrawIdx> x;
  v.clear(), x.clear();
  for (const ImDrawList *dl : dd->CmdLists) {
    v.insert(v.end(), dl->VtxBuffer.begin(), dl->VtxBuffer.end());
    x.insert(x.end(), dl->IdxBuffer.begin(), dl->IdxBuffer.end());
  }
  ctx_->OMSetRenderTargets(1, &to, nullptr);
  const Color4 back(clear);
  ctx_->ClearRenderTargetView(to, back.c);
  if (x.empty()) return;
  const ImVec2 off = dd->DisplayPos, sc = dd->FramebufferScale;
  const float page[4] = {2 * sc.x / w, -2 * sc.y / h, -1 - off.x * 2 * sc.x / w, 1 + off.y * 2 * sc.y / h};
  if (!Fill(vtx_, D3D11_BIND_VERTEX_BUFFER, v.data(), v.size() * sizeof v[0]) || !Fill(idx_, D3D11_BIND_INDEX_BUFFER, x.data(), x.size() * sizeof x[0]) ||
      !Fill(page_cb_, D3D11_BIND_CONSTANT_BUFFER, page, sizeof page))
    return;
  const D3D11_VIEWPORT port{0, 0, (float)w, (float)h, 0, 1};
  const UINT stride = sizeof(ImDrawVert), zero = 0;
  ctx_->RSSetViewports(1, &port);
  ctx_->RSSetState(cut_.Get());
  ctx_->OMSetBlendState(over_.Get(), nullptr, ~0u);
  ctx_->OMSetDepthStencilState(flat_.Get(), 0);
  ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  ctx_->IASetInputLayout(page_in_.Get());
  ctx_->IASetVertexBuffers(0, 1, vtx_.b.GetAddressOf(), &stride, &zero);
  ctx_->IASetIndexBuffer(idx_.b.Get(), sizeof(ImDrawIdx) == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT, 0);
  ctx_->VSSetShader(page_vs_.Get(), nullptr, 0);
  ctx_->GSSetShader(nullptr, nullptr, 0);
  ctx_->VSSetConstantBuffers(0, 1, page_cb_.b.GetAddressOf());
  ctx_->PSSetSamplers(0, 1, soft_.GetAddressOf());
  const void *now = nullptr;  // the picture that's set
  UINT v0 = 0, x0 = 0;
  for (const ImDrawList *dl : dd->CmdLists) {
    for (const ImDrawCmd &c : dl->CmdBuffer) {
      if (c.UserCallback) {
        if (c.UserCallback != ImDrawCallback_ResetRenderState) c.UserCallback(dl, &c);
        continue;
      }
      const D3D11_RECT cut{std::max(0L, (LONG)floorf((c.ClipRect.x - off.x) * sc.x)), std::max(0L, (LONG)floorf((c.ClipRect.y - off.y) * sc.y)),
                           std::min((LONG)w, (LONG)ceilf((c.ClipRect.z - off.x) * sc.x)), std::min((LONG)h, (LONG)ceilf((c.ClipRect.w - off.y) * sc.y))};
      if (cut.left >= cut.right || cut.top >= cut.bottom) continue;
      ID3D11ShaderResourceView *view = nullptr;
      if (c.TexRef._TexData) {
        auto t = textures_.find(c.TexRef._TexData);
        if (t != textures_.end()) view = t->second.second.Get();
      } else if (c.TexRef._TexID != ImTextureID_Invalid) {
        view = seen[(const Picture *)(intptr_t)c.TexRef._TexID];
      }
      if (!view) continue;
      if (view != now) {
        ctx_->PSSetShader(c.TexRef._TexData ? page_ps_.Get() : room_ps_.Get(), nullptr, 0);
        ctx_->PSSetShaderResources(0, 1, &view);
        now = view;
      }
      ctx_->RSSetScissorRects(1, &cut);
      ctx_->DrawIndexed(c.ElemCount, x0 + c.IdxOffset, (INT)(v0 + c.VtxOffset));
      calls++;
    }
    v0 += dl->VtxBuffer.Size, x0 += dl->IdxBuffer.Size;
  }
  ID3D11ShaderResourceView *none = nullptr;
  ctx_->PSSetShaderResources(0, 1, &none);
}

bool Gpu::Draw(ImDrawData *dd, swr::Image &img, uint32_t clear) {
  D3D11_TEXTURE2D_DESC d{};
  d.Width = img.w, d.Height = img.h;
  d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
  d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  d.BindFlags = D3D11_BIND_RENDER_TARGET;
  Com<ID3D11Texture2D> t;
  Com<ID3D11RenderTargetView> to;
  if (!dev_ || FAILED(dev_->CreateTexture2D(&d, nullptr, &t)) || FAILED(dev_->CreateRenderTargetView(t.Get(), nullptr, &to))) return false;
  Draw(dd, to.Get(), img.w, img.h, clear);
  return ReadBack(t.Get(), img);
}

bool Gpu::Draw(const Picture &p, swr::Image &img) { return dev_ && Room(p) && ReadBack(rooms_[&p].done.Get(), img); }

bool Gpu::ReadBack(ID3D11Texture2D *from, swr::Image &img) {
  D3D11_TEXTURE2D_DESC d;
  from->GetDesc(&d);
  d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ, d.MiscFlags = 0;
  Com<ID3D11Texture2D> t;
  D3D11_MAPPED_SUBRESOURCE m;
  if (FAILED(dev_->CreateTexture2D(&d, nullptr, &t))) return false;
  ctx_->CopyResource(t.Get(), from);
  if (FAILED(ctx_->Map(t.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
  img.Resize(d.Width, d.Height);
  for (int y = 0; y < img.h; y++) {
    const uint32_t *row = (const uint32_t *)((const uint8_t *)m.pData + (size_t)y * m.RowPitch);
    uint32_t *to = &img.px[(size_t)y * img.w];
    for (int x = 0; x < img.w; x++)
      to[x] = d.Format == kRoomFormat ? 0xFF000000u | (row[x] >> 22 & 255) << 16 | (row[x] >> 12 & 255) << 8 | (row[x] >> 2 & 255) : row[x];
  }
  ctx_->Unmap(t.Get(), 0);
  return true;
}

// ---------------------------------------------------------------- the room

bool Gpu::MakeRoom() {
  if (body_ps_) return true;
  std::vector<D3D11_INPUT_ELEMENT_DESC> item;
  for (UINT i = 0; i < 8; i++) item.push_back({"ITEM", i, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, i * 16, D3D11_INPUT_PER_INSTANCE_DATA, 1});
  std::vector<D3D11_INPUT_ELEMENT_DESC> body = {
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, p), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, n), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(Vertex, c), D3D11_INPUT_PER_VERTEX_DATA, 0}};
  body.insert(body.end(), item.begin(), item.end());
  ID3D11Device *d = dev_.Get();
  const char *k = kRoomShaders;
  if (!Vs(d, k, "WholeVs", whole_vs_) || !Vs(d, k, "LightVs", light_vs_, item, &item_in_) || !Vs(d, k, "SpotVs", spot_vs_) || !Vs(d, k, "LineVs", line_vs_) ||
      !Vs(d, k, "BodyVs", body_vs_, body, &body_in_) || !Ps(d, k, "FloorPs", floor_ps_) || !Ps(d, k, "LightPs", light_ps_) || !Ps(d, k, "ShadowPs", shadow_ps_) ||
      !Ps(d, k, "RingPs", ring_ps_) || !Ps(d, k, "LinePs", line_ps_))
    return false;
  D3D11_SAMPLER_DESC s{};
  s.Filter = D3D11_FILTER_ANISOTROPIC;
  s.MaxAnisotropy = 4;
  s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
  s.MaxLOD = D3D11_FLOAT32_MAX;
  D3D11_BLEND_DESC b{};
  b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  if (FAILED(d->CreateSamplerState(&s, &around_)) || FAILED(d->CreateBlendState(&b, &solid_))) return false;
  b.RenderTarget[0].RenderTargetWriteMask = 0;
  D3D11_RASTERIZER_DESC r{};
  r.FillMode = D3D11_FILL_SOLID;
  r.CullMode = D3D11_CULL_NONE;
  r.DepthClipEnable = r.MultisampleEnable = TRUE;
  if (FAILED(d->CreateBlendState(&b, &unseen_)) || FAILED(d->CreateRasterizerState(&r, &whole_))) return false;
  auto depth = [&](D3D11_COMPARISON_FUNC f, bool write, Com<ID3D11DepthStencilState> &to) {
    D3D11_DEPTH_STENCIL_DESC z{};
    z.DepthEnable = TRUE;
    z.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    z.DepthFunc = f;
    return SUCCEEDED(d->CreateDepthStencilState(&z, &to));
  };
  return depth(D3D11_COMPARISON_GREATER, true, deep_) && depth(D3D11_COMPARISON_GREATER_EQUAL, false, behind_) && depth(D3D11_COMPARISON_EQUAL, false, same_) &&
         Ps(d, k, "BodyPs", body_ps_);
}

Gpu::Shape *Gpu::ShapeOf(const MeshPtr &m) {
  Shape &s = shapes_[m];
  if (s.n) return &s;
  auto buffer = [&](const void *data, size_t n, UINT kind, Com<ID3D11Buffer> &to) {
    D3D11_BUFFER_DESC d{};
    d.ByteWidth = (UINT)n;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = kind;
    const D3D11_SUBRESOURCE_DATA from{data, 0, 0};
    return n && SUCCEEDED(dev_->CreateBuffer(&d, &from, to.ReleaseAndGetAddressOf()));
  };
  if (!buffer(m->v.data(), m->v.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER, s.v) ||
      !buffer(m->idx.data(), m->idx.size() * sizeof(uint32_t), D3D11_BIND_INDEX_BUFFER, s.idx))
    return nullptr;
  if (m->skin.w > 0) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = m->skin.w, d.Height = m->skin.h;
    d.ArraySize = d.SampleDesc.Count = 1;  // MipLevels 0: down to one pixel
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    Com<ID3D11Texture2D> t;
    if (SUCCEEDED(dev_->CreateTexture2D(&d, nullptr, &t)) && SUCCEEDED(dev_->CreateShaderResourceView(t.Get(), nullptr, &s.skin))) {
      ctx_->UpdateSubresource(t.Get(), 0, nullptr, m->skin.px.data(), m->skin.w * 4, 0);
      ctx_->GenerateMips(s.skin.Get());
    }
  }
  s.n = (UINT)m->idx.size();
  return &s;
}

ID3D11ShaderResourceView *Gpu::Room(const Picture &p) {
  if (p.w <= 0 || p.h <= 0 || !MakeRoom()) return nullptr;
  RoomTarget &t = rooms_[&p];
  t.used = frame_;
  if (t.w != p.w || t.h != p.h) {
    t = RoomTarget();
    D3D11_TEXTURE2D_DESC d{};
    d.Width = p.w, d.Height = p.h;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = kRoomFormat;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(dev_->CreateTexture2D(&d, nullptr, &t.done)) || FAILED(dev_->CreateShaderResourceView(t.done.Get(), nullptr, &t.view))) return nullptr;
    d.BindFlags = D3D11_BIND_RENDER_TARGET;
    UINT q = 0;  // samples a pixel. Fewer in a big picture, where they'd take a lot of memory and its pixels are small
    for (d.SampleDesc.Count = (size_t)p.w * p.h > 3000000 ? 2 : 4; d.SampleDesc.Count > 1; d.SampleDesc.Count /= 2)
      if (SUCCEEDED(dev_->CheckMultisampleQualityLevels(kRoomFormat, d.SampleDesc.Count, &q)) && q) break;
    if (FAILED(dev_->CreateTexture2D(&d, nullptr, &t.color)) || FAILED(dev_->CreateRenderTargetView(t.color.Get(), nullptr, &t.to))) return nullptr;
    d.Format = DXGI_FORMAT_D32_FLOAT;
    d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(dev_->CreateTexture2D(&d, nullptr, &t.depth)) || FAILED(dev_->CreateDepthStencilView(t.depth.Get(), nullptr, &t.deep))) return nullptr;
    t.w = p.w, t.h = p.h, t.used = frame_;
  }
  for (auto i = shapes_.begin(); i != shapes_.end();) i = i->first.use_count() == 1 ? shapes_.erase(i) : std::next(i);

  const Scene &s = p.s;
  const Eye &e = p.e;
  RoomData r{};
  Set(r.eye, e.at, e.f), Set(r.right, e.right, e.cx), Set(r.up, e.up, e.cy), Set(r.fwd, e.fwd, p.px);
  const Vec mid = s.box.Mid(), size = s.box.hi - s.box.lo;
  r.mid[0] = mid.x, r.mid[1] = mid.z, r.mid[2] = hypotf(size.x, size.z) * 0.62f + 1.2f, r.mid[3] = s.have_area;
  float turn = 0;
  for (int i = 0; i < 4; i++) turn += s.area[i].x * s.area[(i + 1) % 4].z - s.area[(i + 1) % 4].x * s.area[i].z;
  for (int i = 0; i < 4 && s.have_area; i++) {
    const Vec a = s.area[i], b = s.area[(i + 1) % 4], d = Unit({b.x - a.x, 0, b.z - a.z});
    const float o = turn > 0 ? 1.f : -1.f, x = d.z * o, z = -d.x * o;
    r.area[i][0] = x, r.area[i][1] = z, r.area[i][2] = -(x * a.x + z * a.z);
  }
  r.size[0] = (float)p.w, r.size[1] = (float)p.h;
  memcpy(r.accent, Color4(ui::col::accent).c, sizeof r.accent);

  // everything there is to draw, in one list. How many of each kind follow each other in it
  static std::vector<Item> items;
  items.clear();
  auto color = [](Item &it, int i, ImU32 c, float a) { memcpy(it.v[i], Color4(c, a).c, sizeof it.v[i]); };
  for (const Thing &d : s.things)
    if (d.light && d.on) {
      Item it{};
      Set(it.v[0], d.at, 0), Set(it.v[1], {-d.R[2], -d.R[5], -d.R[8]}, 0), Set(it.v[2], {d.R[0], d.R[3], d.R[6]}, 0), Set(it.v[3], {d.R[1], d.R[4], d.R[7]}, 0);
      items.push_back(it);
    }
  const UINT lights = (UINT)items.size(), n = (UINT)p.order.size();
  for (int i : p.order) {
    const Thing &d = s.things[i];
    const float high = std::max(0.f, d.at.y), wide = d.mesh->size * d.scale * 0.62f + 0.10f * std::min(high, 1.5f);
    Item it{{{d.at.x, d.at.z, wide, 0.5f / (1 + 1.1f * high)}}};
    color(it, 1, IM_COL32(6, 7, 9, 255), wide);
    items.push_back(it);
  }
  for (int i : p.order) {
    const Thing &d = s.things[i];
    float ring = std::max(0.045f, 8.5f * p.px * e.See({d.at.x, 0, d.at.z}).z / e.f), next = ring * 3;  // where devices stand close together their rings are smaller
    for (int k : p.order)
      if (k != i) next = std::min(next, hypotf(s.things[k].at.x - d.at.x, s.things[k].at.z - d.at.z));
    ring = std::clamp(next * 0.42f, ring * 0.4f, ring);
    Item it{{{d.at.x, d.at.z, ring, 0}}};
    color(it, 1, d.on ? ui::col::good : ui::col::faint, ring * 1.7f);
    items.push_back(it);
  }
  // Each device has a part of the depth for itself, the nearest one's in front: they're drawn larger than they are, and
  // still don't go through each other
  UINT lines = 0;
  for (UINT k = 0; k < n; k++) {
    const Thing &d = s.things[p.order[k]];
    Vec a = e.See(d.at), b = e.See({d.at.x, 0, d.at.z});
    if (!Cut(a, b)) continue;
    a = e.Put(a), b = e.Put(b);
    if (hypotf(b.x - a.x, b.y - a.y) < 0.5f) continue;
    Item it{{{a.x, a.y, b.x, b.y}, {}, {p.px, (float)k / n}}};
    color(it, 1, ui::col::dim, d.on ? 0.34f : 0.2f);
    items.push_back(it);
    lines++;
  }
  struct Body {
    MeshPtr mesh, skin;
    bool on;
    UINT at, n;
  };
  std::vector<std::pair<MeshPtr, UINT>> bodies;
  for (UINT k = 0; k < n; k++) {
    const Thing &d = s.things[p.order[k]];
    bodies.push_back({d.mesh->small && d.mesh->size * d.scale * e.f < 100 * d.away ? d.mesh->small : d.mesh, k});
  }
  // the ones that track, equal ones together, and then the see-through ones from the back
  std::stable_sort(bodies.begin(), bodies.end(), [&](auto &a, auto &b) {
    const bool x = s.things[p.order[a.second]].on, y = s.things[p.order[b.second]].on;
    return x != y ? x : x && a.first < b.first;
  });
  std::vector<Body> draws;
  for (auto &[mesh, k] : bodies) {
    const Thing &d = s.things[p.order[k]];
    const float *R = d.R;
    auto own = [&](Vec v) { return Vec{R[0] * v.x + R[3] * v.y + R[6] * v.z, R[1] * v.x + R[4] * v.y + R[7] * v.z, R[2] * v.x + R[5] * v.y + R[8] * v.z}; };
    const Vec c = e.See(d.at), eye = own(Unit(e.at - d.at)), key = own(Unit(Vec{0, 1.1f, 0} - e.right * 0.75f - e.fwd * 0.7f));  // from above on the left, from the eye's side
    const Vec far_corner{std::max(fabsf(mesh->lo.x), fabsf(mesh->hi.x)), std::max(fabsf(mesh->lo.y), fabsf(mesh->hi.y)), std::max(fabsf(mesh->lo.z), fabsf(mesh->hi.z))};
    // most devices are black. Here that's a gray, or they'd be holes in the page, and a lighter one while they're small
    const float little = std::clamp((190 - std::max(d.x1 - d.x0, d.y1 - d.y0)) / 110, 0.f, 1.f);
    Item it{};
    Set(it.v[0], own(e.right) * d.scale, c.x), Set(it.v[1], own(e.up) * d.scale, c.y), Set(it.v[2], own(e.fwd) * d.scale, c.z);
    Set(it.v[3], key, std::max(kNear, c.z - Len(far_corner) * d.scale * 1.01f));
    Set(it.v[4], own({0, 1, 0}), 46 + 50 * little), Set(it.v[5], eye, 104 + 76 * little);
    Set(it.v[6], Unit(key + eye), (float)k / n);
    it.v[7][0] = (float)(k + 1) / n, it.v[7][1] = d.on;
    if (!draws.empty() && d.on && draws.back().mesh == mesh) draws.back().n++;
    else draws.push_back({mesh, d.mesh, d.on, (UINT)items.size(), 1});
    items.push_back(it);
  }

  if (items.empty()) items.emplace_back();  // a room with nothing in it
  const float black[4] = {0, 0, 0, 1};
  const D3D11_VIEWPORT port{0, 0, (float)p.w, (float)p.h, 0, 1};
  if (!Fill(room_cb_, D3D11_BIND_CONSTANT_BUFFER, &r, sizeof r) || !Fill(items_, D3D11_BIND_VERTEX_BUFFER, items.data(), items.size() * sizeof(Item))) return nullptr;
  ctx_->ClearState();
  ctx_->OMSetRenderTargets(1, t.to.GetAddressOf(), t.deep.Get());
  ctx_->ClearRenderTargetView(t.to.Get(), black);
  ctx_->ClearDepthStencilView(t.deep.Get(), D3D11_CLEAR_DEPTH, 0, 0);
  ctx_->RSSetViewports(1, &port);
  ctx_->RSSetState(whole_.Get());
  ctx_->VSSetConstantBuffers(0, 1, room_cb_.b.GetAddressOf());
  ctx_->PSSetConstantBuffers(0, 1, room_cb_.b.GetAddressOf());
  ctx_->PSSetSamplers(0, 1, around_.GetAddressOf());
  const UINT stride[2] = {sizeof(Vertex), sizeof(Item)}, zero[2] = {};
  ctx_->IASetVertexBuffers(1, 1, items_.b.GetAddressOf(), &stride[1], zero);
  auto draw = [&](ID3D11VertexShader *vs, ID3D11PixelShader *ps, UINT corners, UINT count, UINT first) {
    if (!count) return;
    ctx_->VSSetShader(vs, nullptr, 0);
    ctx_->PSSetShader(ps, nullptr, 0);
    ctx_->DrawInstanced(corners, count, 0, first);
    calls++;
  };
  ctx_->OMSetDepthStencilState(flat_.Get(), 0);
  ctx_->OMSetBlendState(solid_.Get(), nullptr, ~0u);
  ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  draw(whole_vs_.Get(), floor_ps_.Get(), 3, 1, 0);
  ctx_->OMSetBlendState(over_.Get(), nullptr, ~0u);
  ctx_->IASetInputLayout(item_in_.Get());
  draw(light_vs_.Get(), light_ps_.Get(), kLightCorners, lights, 0);
  ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  draw(spot_vs_.Get(), shadow_ps_.Get(), 4, n, lights);
  draw(spot_vs_.Get(), ring_ps_.Get(), 4, n, lights + n);

  auto body = [&](const Body &b) {
    const Shape *shape = ShapeOf(b.mesh), *skin = b.skin == b.mesh ? shape : ShapeOf(b.skin);
    if (!shape || !skin) return;
    ctx_->IASetVertexBuffers(0, 1, shape->v.GetAddressOf(), &stride[0], zero);
    ctx_->IASetIndexBuffer(shape->idx.Get(), DXGI_FORMAT_R32_UINT, 0);
    ctx_->PSSetShaderResources(0, 1, skin->skin.GetAddressOf());
    ctx_->DrawIndexedInstanced(shape->n, b.n, 0, 0, b.at);
    calls++;
  };
  auto for_bodies = [&] {
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->IASetInputLayout(body_in_.Get());
    ctx_->VSSetShader(body_vs_.Get(), nullptr, 0);
    ctx_->PSSetShader(body_ps_.Get(), nullptr, 0);
  };
  for_bodies();
  ctx_->OMSetBlendState(solid_.Get(), nullptr, ~0u);
  ctx_->OMSetDepthStencilState(deep_.Get(), 0);
  for (const Body &b : draws)
    if (b.on) body(b);
  ctx_->OMSetBlendState(over_.Get(), nullptr, ~0u);
  ctx_->OMSetDepthStencilState(behind_.Get(), 0);
  ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  ctx_->IASetInputLayout(item_in_.Get());
  draw(line_vs_.Get(), line_ps_.Get(), 4, lines, lights + 2 * n);
  for_bodies();
  for (const Body &b : draws)
    if (!b.on) {  // its depth first, so that only its front is seen
      ctx_->OMSetBlendState(unseen_.Get(), nullptr, ~0u);
      ctx_->OMSetDepthStencilState(deep_.Get(), 0);
      body(b);
      ctx_->OMSetBlendState(over_.Get(), nullptr, ~0u);
      ctx_->OMSetDepthStencilState(same_.Get(), 0);
      body(b);
    }
  ctx_->ClearState();
  ctx_->ResolveSubresource(t.done.Get(), 0, t.color.Get(), 0, kRoomFormat);
  rooms++;
  return t.view.Get();
}

// ---------------------------------------------------------------- a window

bool Screen::Start(const Gpu &gpu, HWND hwnd, int w, int h) {
  Stop(gpu);
  dev_ = gpu.Device();
  Com<IDXGIDevice> dxgi;
  Com<IDXGIAdapter> on;
  Com<IDXGIFactory2> make;
  if (!dev_ || FAILED(dev_.As(&dxgi)) || FAILED(dxgi->GetAdapter(&on)) || FAILED(on->GetParent(IID_PPV_ARGS(&make)))) return false;
  DXGI_SWAP_CHAIN_DESC1 d{};
  d.Width = std::max(1, w), d.Height = std::max(1, h);
  d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  d.SampleDesc.Count = 1;
  d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  d.BufferCount = 2;
  d.Scaling = DXGI_SCALING_NONE;
  d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  if (FAILED(make->CreateSwapChainForHwnd(dev_.Get(), hwnd, &d, nullptr, nullptr, &chain_))) return false;
  make->MakeWindowAssociation(hwnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
  const DXGI_RGBA back{15 / 255.f, 17 / 255.f, 19 / 255.f, 1};  // ui::col::bg, where the window just got bigger
  chain_->SetBackgroundColor(&back);
  return Aim();
}

void Screen::Stop(const Gpu &gpu) {
  to_.Reset(), chain_.Reset(), dev_.Reset();
  if (gpu.Context()) gpu.Context()->ClearState(), gpu.Context()->Flush();  // a window can't have a new one before the old one is gone
}

bool Screen::Aim() {
  Com<ID3D11Texture2D> t;
  return SUCCEEDED(chain_->GetBuffer(0, IID_PPV_ARGS(&t))) && SUCCEEDED(dev_->CreateRenderTargetView(t.Get(), nullptr, to_.ReleaseAndGetAddressOf()));
}

bool Screen::Size(int w, int h) {
  if (!chain_) return false;
  to_.Reset();
  Com<ID3D11DeviceContext> ctx;
  dev_->GetImmediateContext(&ctx);
  ctx->ClearState();
  return SUCCEEDED(chain_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0)) && Aim();
}

}  // namespace lhs
