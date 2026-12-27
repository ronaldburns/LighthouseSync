// LighthouseSync dashboard: what runs on the graphics card (gpu_win.cpp)
#pragma once

namespace lhs {

// Dear ImGui's page
const char kPageShaders[] = R"(
cbuffer Page : register(b0) { float4 to; };  // from pixels to the target: times xy, plus zw
Texture2D picture : register(t0);
SamplerState soft : register(s0);

struct Corner { float2 pos : POSITION; float2 uv : TEXCOORD; float4 color : COLOR; };
struct Pixel { float4 pos : SV_Position; float4 color : COLOR; float2 uv : TEXCOORD; };

Pixel PageVs(Corner c) {
  Pixel p;
  p.pos = float4(c.pos * to.xy + to.zw, 0, 1);
  p.color = c.color;
  p.uv = c.uv;
  return p;
}

float4 PagePs(Pixel p) : SV_Target { return p.color * picture.Sample(soft, p.uv); }

// the room: it has finer steps than the page, spread here so that the soft gradients show none
float4 RoomPs(Pixel p) : SV_Target {
  static const float spread[16] = {0.03, 0.53, 0.16, 0.66, 0.78, 0.28, 0.91, 0.41, 0.22, 0.72, 0.09, 0.59, 0.97, 0.47, 0.84, 0.34};
  float4 c = p.color * picture.Sample(soft, p.uv);
  c.rgb += (spread[(uint)p.pos.y % 4 * 4 + (uint)p.pos.x % 4] - 0.5) / 255;
  return c;
}
)";

// The room in 3D. Metres, and pixels on the picture
const char kRoomShaders[] = R"(
cbuffer Room : register(b0) {
  float4 eye;      // where it is. w: pixels per metre at a metre away
  float4 right;    // w: the picture's middle, across
  float4 up;       // w: and down
  float4 fwd;      // w: the pixels of a line that's one wide at 100%
  float4 mid;      // the room's middle: x, z. How far the floor goes from it, and whether there's a play area
  float4 area[4];  // its sides: which way is out, x and z, and how far from the origin
  float4 size;     // the picture's
  float4 accent;
};
Texture2D skin : register(t0);
SamplerState around : register(s0);

struct Item { float4 v[8] : ITEM; };  // one of the things to draw. What's in it depends on the shader

float3 See(float3 p) { p -= eye.xyz; return float3(dot(p, right.xyz), dot(p, up.xyz), dot(p, fwd.xyz)); }
float4 Put(float3 s, float z) {
  return float4((right.w * 2 / size.x - 1) * s.z + eye.w * 2 / size.x * s.x, (1 - up.w * 2 / size.y) * s.z + eye.w * 2 / size.y * s.y, z, s.z);
}

// ---- the floor

struct Ground { bool on; float2 at, x, y; };  // the place on it, and how that changes a pixel to the right and down

Ground Under(float2 px) {
  const float s = (up.w - px.y) / eye.w, r = (px.x - right.w) / eye.w, down = -(fwd.y + up.y * s);
  Ground g;
  g.on = down > 1e-4;
  const float t = eye.y / max(down, 1e-4);
  g.at = eye.xz + t * (fwd.xz + up.xz * s + right.xz * r);
  g.x = t * right.xz / eye.w;
  g.y = (eye.xz - g.at) * up.y / (eye.w * max(down, 1e-4)) - t * up.xz / eye.w;
  return g;
}

float4 WholeVs(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, 0, 1); }

float4 FloorPs(float4 pos : SV_Position) : SV_Target {
  float3 c = lerp(float3(25, 28, 32), float3(20, 22, 26), pos.y / size.y) / 255;
  const Ground g = Under(pos.xy);
  if (!g.on) return float4(c, 1);
  const float2 off = g.at - mid.xy;
  const float fade = saturate(1 - dot(off, off) / (mid.z * mid.z)), thin = fwd.w;
  const float2 wide = sqrt(g.x * g.x + g.y * g.y) + 1e-6;  // how much floor a pixel covers
  c = lerp(c, float3(43, 47, 54) / 255, fade * fade);
  // a line each metre. Where it's thinner than a pixel it gets weaker instead
  const float least = 0.004 * thin;
  const float2 near_by = round(g.at), h = min(max(least, wide * 0.5 * thin), wide * 0.8 * thin);
  float2 on = saturate((h - abs(g.at - near_by)) / wide + 0.5) * saturate(least * 5 / h);
  on *= abs(near_by) < 0.5 ? 0.55 : 0.27;
  c = lerp(c, float3(104, 112, 124) / 255, max(on.x, on.y) * fade);
  if (mid.w) {
    float d = -1e9, across = 0;
    for (int k = 0; k < 4; k++) {
      const float dk = dot(g.at, area[k].xy) + area[k].z;
      if (dk > d) d = dk, across = area[k].x * area[k].x;
    }
    const float w = sqrt(lerp(wide.y * wide.y, wide.x * wide.x, across)), far_off = abs(d) / 0.075;
    const float edge = saturate((w * 0.8 * thin - abs(d)) / w + 0.5) * 0.62;
    const float glow = 0.20 / (1 + far_off * far_off) + (d < 0 ? 0.045 : 0);
    c = lerp(c, accent.rgb, max(edge, glow) * saturate(fade * 5));
  }
  return float4(c, 1);
}

// ---- A base station's light: a cone that gets weaker with the distance and toward its own edge.
// 0: where it is, 1: the way it looks, 2: its right, 3: its up

struct Light { float4 pos : SV_Position; noperspective float a : ALPHA; };

Light LightVs(Item t, uint id : SV_VertexID) {
  static const float2 corner[6] = {float2(0, 0), float2(0, 1), float2(1, 1), float2(0, 0), float2(1, 1), float2(1, 0)};
  const uint n = id / 6;
  const float a = (n % 32 + corner[id % 6].x) * (6.28318531 / 32), d = (n / 32 + corner[id % 6].y) / 4, wide = 0.67450852;
  const float3 to_side = t.v[2].xyz * cos(a) + t.v[3].xyz * sin(a), at = t.v[0].xyz + (t.v[1].xyz + to_side * wide) * (2.3 * d);
  const float facing = dot(normalize(to_side - t.v[1].xyz * wide), normalize(at - eye.xyz));
  Light l;
  l.pos = Put(See(at), 0);
  l.a = 0.13 * (1 - d) * (1 - d) * facing * facing;
  return l;
}

float4 LightPs(Light l) : SV_Target { return float4(accent.rgb, l.a); }

// ---- What's on the floor around a device: a soft shadow, and a ring that says whether it tracks.
// 0: where, x and z, its radius, and how dark, 1: the colour, and how far it reaches

struct Spot { float4 pos : SV_Position; nointerpolation float4 at : AT; nointerpolation float4 color : COLOR; };

Spot SpotVs(Item t, uint id : SV_VertexID) {
  Spot s;
  s.at = t.v[0];
  s.color = t.v[1];
  s.pos = Put(See(float3(s.at.x + (id & 1 ? s.color.w : -s.color.w), 0, s.at.y + (id & 2 ? s.color.w : -s.color.w))), 0);
  return s;
}

float4 ShadowPs(Spot s) : SV_Target {
  const float2 off = Under(s.pos.xy).at - s.at.xy;
  const float k = saturate(1 - dot(off, off) / (s.at.z * s.at.z));
  return float4(s.color.rgb, s.at.w * k * k);
}

float4 RingPs(Spot s) : SV_Target {
  const Ground g = Under(s.pos.xy);
  const float2 off = g.at - s.at.xy;
  const float d = max(length(off), 1e-5), w = max(length(float2(dot(g.x, off), dot(g.y, off))) / d, 1e-6);
  const float around_it = (d - s.at.z) / (s.at.z * 0.7), glow = saturate(1 - around_it * around_it);
  const float ring = saturate((w * 0.65 * fwd.w - abs(d - s.at.z)) / w + 0.5) * 0.62;
  return float4(s.color.rgb, max(ring, glow * glow * 0.16));
}

// ---- a line from a device to the floor. 0: both ends on the picture, 1: the colour, 2: how wide, and how far back

struct Line { float4 pos : SV_Position; nointerpolation float4 ends : ENDS; nointerpolation float4 color : COLOR; nointerpolation float wide : WIDE; };

Line LineVs(Item t, uint id : SV_VertexID) {
  Line l;
  l.ends = t.v[0], l.color = t.v[1], l.wide = t.v[2].x;
  const float2 along = normalize(l.ends.zw - l.ends.xy), side = float2(-along.y, along.x) * (l.wide * 0.5 + 1);
  const float2 p = (id & 1 ? l.ends.zw + along : l.ends.xy - along) + (id & 2 ? side : -side);
  l.pos = float4(p.x * 2 / size.x - 1, 1 - p.y * 2 / size.y, t.v[2].y, 1);
  return l;
}

float4 LinePs(Line l) : SV_Target {
  const float2 to = l.ends.zw - l.ends.xy, p = l.pos.xy - l.ends.xy;
  const float n = length(to), along = dot(p, to) / n, off = abs(p.x * to.y - p.y * to.x) / n;
  return float4(l.color.rgb, l.color.a * saturate(l.wide * 0.5 + 0.5 - off) * saturate(min(along, n - along) + 0.5));
}

// ---- A device. 0 to 2: the picture's right, up and away from it as the model has them, and where it is seen,
// 3: the light's side, and the nearest it gets, 4: which way is up, and how bright black is, 5: the eye's side, and how
// bright its edge is, 6: between the light and the eye, and its place in the depth: from, 7: to, and whether it tracks

struct Body {
  float4 pos : SV_Position;
  float3 n : NORMAL;
  float2 uv : TEXCOORD;
  float4 color : COLOR;
  nointerpolation float4 key : KEY, sky : SKY, look : LOOK;
  nointerpolation float3 half_way : HALF;
  nointerpolation float on : ON;
};

Body BodyVs(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD, float4 color : COLOR, Item t) {
  const float3 s = float3(dot(p, t.v[0].xyz) + t.v[0].w, dot(p, t.v[1].xyz) + t.v[1].w, dot(p, t.v[2].xyz) + t.v[2].w);
  Body b;
  b.pos = Put(s, t.v[6].w * s.z + (t.v[7].x - t.v[6].w) * t.v[3].w);
  b.n = n, b.uv = uv, b.color = color;
  b.key = t.v[3], b.sky = t.v[4], b.look = t.v[5], b.half_way = t.v[6].xyz, b.on = t.v[7].y;
  return b;
}

float4 BodyPs(Body b) : SV_Target {
  const float3 n = normalize(b.n);
  const float facing = dot(n, b.look.xyz), rise = dot(n, b.sky.xyz), side = 1 - saturate(facing);
  clip(facing + 0.3);  // the far side
  const float lit = 0.46 + 0.20 * rise + 0.62 * saturate((dot(n, b.key.xyz) + 0.2) / 1.2);
  const float rim = side * side * side * (0.75 + 0.25 * rise) + 0.28 * pow(saturate(dot(n, b.half_way)), 16);
  const float3 own = b.uv.x < 0 ? b.color.rgb : skin.Sample(around, b.uv).rgb;
  float3 c = (b.sky.w * float3(1, 1.06, 1.17) + float3(0.68, 0.67, 0.66) * 255 * own) * lit + b.look.w * float3(1, 1.1, 1.25) * rim;
  c = c < 150 ? c : 150 + 80 * (c - 150) / (c - 70);  // no glaring white
  if (b.on) return float4(c / 255, 1);
  return float4(dot(c, float3(2, 5, 1)) / 8 * float3(0.93, 0.96, 1) / 255, 0.45);
}
)";

}  // namespace lhs
