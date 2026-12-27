#include "model_files.h"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "../common/json.h"

#pragma comment(lib, "windowscodecs.lib")

namespace fs = std::filesystem;

namespace lhs {
namespace {

std::string Slurp(const fs::path &p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

bool Json(const fs::path &p, JVal &v) {
  const std::string s = Slurp(p);
  return !s.empty() && JParser(s.data(), s.size()).Parse(v);
}

fs::path SteamVr() {
  wchar_t dir[MAX_PATH] = L"";
  GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH);
  JVal v;
  if (!Json(fs::path(dir) / "openvr" / "openvrpaths.vrpath", v)) return {};
  const JVal *r = v.get("runtime");
  if (!r || r->a.empty()) return {};
  MultiByteToWideChar(CP_UTF8, 0, r->a[0].s.c_str(), -1, dir, MAX_PATH);
  return dir;
}

fs::path Folder(std::string name) {
  const fs::path vr = SteamVr();
  std::error_code ec;
  if (vr.empty()) return {};
  std::string driver;
  if (!name.empty() && name[0] == '{' && name.find('}') != std::string::npos) {
    driver = name.substr(1, name.find('}') - 1);
    name.erase(0, name.find('}') + 1);
  }
  const fs::path in = fs::path("resources") / "rendermodels" / name;
  if (!driver.empty()) return fs::is_directory(vr / "drivers" / driver / in, ec) ? vr / "drivers" / driver / in : fs::path();
  if (fs::is_directory(vr / in, ec)) return vr / in;
  for (auto &d : fs::directory_iterator(vr / "drivers", ec))
    if (fs::is_directory(d.path() / in, ec)) return d.path() / in;
  return {};
}

bool Tga(const fs::path &p, std::vector<uint8_t> &px, int &w, int &h) {
  const std::string s = Slurp(p);
  const uint8_t *d = (const uint8_t *)s.data();
  if (s.size() < 18 || (d[2] != 2 && d[2] != 10) || (d[16] != 24 && d[16] != 32)) return false;
  w = d[12] | d[13] << 8, h = d[14] | d[15] << 8;
  const int n = d[16] / 8;
  const bool down = d[17] & 0x20, packed = d[2] == 10;
  size_t at = 18 + d[0];
  px.assign((size_t)w * h * 4, 255);
  for (size_t i = 0, all = (size_t)w * h; i < all;) {
    size_t run = 1;
    bool same = false;
    if (packed) {
      if (at >= s.size()) return false;
      run = (d[at] & 127) + 1, same = d[at] & 128, at++;
    }
    for (size_t k = 0; k < run && i < all; k++, i++) {
      if (at + n > s.size()) return false;
      const size_t y = i / w, to = ((down ? y : h - 1 - y) * w + i % w) * 4;
      px[to] = d[at + 2], px[to + 1] = d[at + 1], px[to + 2] = d[at];
      if (!same || k + 1 == run) at += n;
    }
  }
  return true;
}

bool Picture(const fs::path &p, std::vector<uint8_t> &px, int &w, int &h) {
  if (_wcsicmp(p.extension().c_str(), L".tga") == 0) return Tga(p, px, w, h);
  (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  IWICImagingFactory *f = nullptr;
  IWICBitmapDecoder *d = nullptr;
  IWICBitmapFrameDecode *frame = nullptr;
  IWICFormatConverter *c = nullptr;
  UINT uw = 0, uh = 0;
  bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
            SUCCEEDED(f->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
            SUCCEEDED(d->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&c)) &&
            SUCCEEDED(c->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
            SUCCEEDED(c->GetSize(&uw, &uh)) && uw && uh;
  if (ok) {
    w = (int)uw, h = (int)uh;
    px.resize((size_t)w * h * 4);
    ok = SUCCEEDED(c->CopyPixels(nullptr, uw * 4, (UINT)px.size(), px.data()));
  }
  if (c) c->Release();
  if (frame) frame->Release();
  if (d) d->Release();
  if (f) f->Release();
  return ok;
}

// one .obj, each of its materials a part of the model
void Obj(const fs::path &dir, const std::string &file, room::MeshMaker &to, std::map<std::string, int> &textures) {
  struct Material { int texture = -1; uint32_t c = 0xFF808080u; };
  std::map<std::string, Material> materials;
  const std::string obj = Slurp(dir / file);
  std::vector<room::Vec> p, n;
  std::vector<std::pair<float, float>> uv;
  std::vector<room::Vertex> v;
  std::vector<uint32_t> idx;
  Material now;
  std::map<std::array<long, 3>, uint32_t> same;  // corners that several triangles have
  auto flush = [&] {
    if (!idx.empty()) to.Add(v, idx, nullptr, now.texture);
    v.clear(), idx.clear(), same.clear();
  };
  std::istringstream in(obj);
  std::string line, word;
  while (std::getline(in, line)) {
    const char *s = line.c_str();
    char *e;
    auto num = [&] { const float x = strtof(s, &e); s = e; return x; };
    if (!strncmp(s, "v ", 2)) {
      s += 2;
      const float x = num(), y = num(), z = num();
      p.push_back({x, y, z});
    } else if (!strncmp(s, "vn ", 3)) {
      s += 3;
      const float x = num(), y = num(), z = num();
      n.push_back({x, y, z});
    } else if (!strncmp(s, "vt ", 3)) {
      s += 3;
      const float x = num(), y = num();
      uv.push_back({x, 1 - y});
    } else if (!strncmp(s, "f ", 2)) {
      s += 2;
      std::vector<uint32_t> face;
      while (*s == ' ' || (*s >= '0' && *s <= '9') || *s == '-') {
        long i[3] = {};
        i[0] = strtol(s, &e, 10);
        if (e == s) break;
        s = e;
        for (int k = 1; k < 3 && *s == '/'; k++) {
          s++;
          i[k] = strtol(s, &e, 10);
          s = e;
        }
        auto at = [](long k, size_t size) { return k > 0 ? (size_t)k - 1 : size + k; };
        room::Vertex q;
        if (at(i[0], p.size()) >= p.size()) return;
        q.p = p[at(i[0], p.size())];
        if (i[1] && at(i[1], uv.size()) < uv.size()) q.u = uv[at(i[1], uv.size())].first, q.v = uv[at(i[1], uv.size())].second;
        if (i[2] && at(i[2], n.size()) < n.size()) q.n = n[at(i[2], n.size())];
        q.c = now.c;
        const auto had = same.emplace(std::array<long, 3>{i[0], i[1], i[2]}, (uint32_t)v.size());
        face.push_back(had.first->second);
        if (had.second) v.push_back(q);
      }
      for (size_t k = 2; k < face.size(); k++) idx.insert(idx.end(), {face[0], face[k - 1], face[k]});
    } else if (!strncmp(s, "usemtl ", 7)) {
      flush();
      word = s + 7;
      while (!word.empty() && isspace((unsigned char)word.back())) word.pop_back();
      now = materials.count(word) ? materials[word] : Material();
    } else if (!strncmp(s, "mtllib ", 7)) {
      word = s + 7;
      while (!word.empty() && isspace((unsigned char)word.back())) word.pop_back();
      std::istringstream mtl(Slurp(dir / word));
      Material *m = nullptr;
      while (std::getline(mtl, line)) {
        std::istringstream l(line);
        l >> word;
        if (word == "newmtl") {
          l >> word;
          m = &materials[word];
        } else if (m && word == "Kd") {
          float r = 0.5f, g = 0.5f, b = 0.5f;
          l >> r >> g >> b;
          m->c = 0xFF000000u | (uint32_t)(b * 255) << 16 | (uint32_t)(g * 255) << 8 | (uint32_t)(r * 255);
        } else if (m && word == "map_Kd") {
          l >> word;
          if (!textures.count(word)) {
            std::vector<uint8_t> px;
            int w = 0, h = 0;
            const int id = (int)textures.size();
            textures[word] = -1;
            if (Picture(dir / word, px, w, h)) to.Texture(id, px.data(), w, h), textures[word] = id;
          }
          m->texture = textures[word];
          now = *m;  // for a file that doesn't say which it uses
        }
      }
    }
  }
  flush();
}

}  // namespace

room::MeshPtr LoadModelFiles(const std::string &name) {
  const fs::path dir = Folder(name);
  if (dir.empty()) return nullptr;
  const std::string own = dir.filename().string();
  room::MeshMaker made;
  std::map<std::string, int> textures;
  int parts = 0;
  JVal v;
  if (Json(dir / (own + ".json"), v))
    if (const JVal *c = v.get("components"))
      for (auto &part : c->o) {
        const JVal *file = part.second.get("filename"), *vis = part.second.get("visibility"), *def = vis ? vis->get("default") : nullptr;
        if (!file || (def && !def->b) || room::SkipPart(part.first)) continue;
        Obj(dir, file->s, made, textures);
        parts++;
      }
  if (!parts) Obj(dir, own + ".obj", made, textures);
  return made.Done();
}

}  // namespace lhs
