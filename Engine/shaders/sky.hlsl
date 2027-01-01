#include "common.hlsli"

struct PixelIn
{
    float4 position : SV_Position;
    float2 ndc : NDC;
};

PixelIn VSMain(uint id : SV_VertexID)
{
    PixelIn o;
    float2 uv;
    fullscreenTriangle(id, uv, o.position);
    o.ndc = o.position.xy;
    return o;
}

float4 PSMain(PixelIn i) : SV_Target
{
    const float4 world = mul(float4(i.ndc, 1, 1), inverseViewProj);
    const float3 dir = normalize(world.xyz / world.w - cameraPos.xyz);
    const float sun = saturate(dot(dir, sunDirection.xyz));
    float3 color = skyColor(dir);
    color += sunColor.rgb * (pow(sun, 12) * 0.05 + pow(sun, 200) * 0.25 + smoothstep(0.9994, 0.9997, sun) * 6);
    return float4(color, 1);
}
