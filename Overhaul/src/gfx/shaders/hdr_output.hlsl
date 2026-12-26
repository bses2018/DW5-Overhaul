// The finished picture of the game, drawn onto the screen's own picture (linear, 1.0 = 80 nits).
// The game's values are gamma-encoded: 1.0 is white, what lies above comes from light added on top.
Texture2D<float4> g_picture : register(t0);
SamplerState g_linear : register(s0);
cbuffer Settings : register(b0) {
  float g_hdr;        // 1: HDR; 0: as on an ordinary screen
  float g_white;      // nits of the game's white
  float g_peak;       // nits of the screen's brightest
  float g_highlight;  // how strongly light above white shows
};

void OutputVS(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0) {
  uv = float2(id << 1 & 2, id & 2);
  pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 FromSrgb(float3 c) {
  return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

// Untouched up to `start`, then ever closer to `peak`, without an edge.
float RollOff(float y, float start, float peak) {
  const float room = peak - start;
  return start + room * (1 - exp(-(y - start) / room));
}

float4 OutputPS(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
  const float3 c = max(g_picture.SampleLevel(g_linear, uv, 0).rgb, 0);
  if (g_hdr < 0.5) return float4(FromSrgb(saturate(c)) * g_white / 80, 1);
  float3 light = pow(saturate(c), 2.2) + g_highlight * max(c - 1, 0);
  const float peak = max(g_peak / g_white, 1.001);
  const float start = min(1, peak * 0.5);
  const float y = dot(light, float3(0.2126, 0.7152, 0.0722));
  if (y > start) light *= RollOff(y, start, peak) / y;
  return float4(min(light, peak) * g_white / 80, 1);
}
