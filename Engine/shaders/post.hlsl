#include "common.hlsli"

cbuffer Post : register(b1)
{
    float2 texel;
    float threshold;
    float bloomStrength;
    float exposure;
    float3 unused;
};

Texture2D<float4> source : register(t0);
Texture2D<float4> bloom : register(t1);
SamplerState linearClamp : register(s1);

struct PixelIn
{
    float4 position : SV_Position;
    float2 uv : UV;
};

PixelIn VSMain(uint id : SV_VertexID)
{
    PixelIn o;
    fullscreenTriangle(id, o.uv, o.position);
    return o;
}

float4 PSDown(PixelIn i) : SV_Target
{
    float3 c = source.Sample(linearClamp, i.uv + texel * float2(-1, -1)).rgb
             + source.Sample(linearClamp, i.uv + texel * float2( 1, -1)).rgb
             + source.Sample(linearClamp, i.uv + texel * float2(-1,  1)).rgb
             + source.Sample(linearClamp, i.uv + texel * float2( 1,  1)).rgb;
    c = min(c * 0.25, 20);
    const float brightness = max(c.r, max(c.g, c.b));
    return float4(c * max(brightness - threshold, 0) / max(brightness, 1e-4), 1);
}

float4 PSUp(PixelIn i) : SV_Target
{
    float3 c = source.Sample(linearClamp, i.uv).rgb * 4;
    for (int k = 0; k < 4; ++k)
    {
        const float2 side = k < 2 ? float2(k * 2 - 1, 0) : float2(0, k * 2 - 5);
        const float2 corner = float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1);
        c += source.Sample(linearClamp, i.uv + side * texel).rgb * 2;
        c += source.Sample(linearClamp, i.uv + corner * texel).rgb;
    }
    return float4(c / 16, 1);
}

float4 PSFinal(PixelIn i) : SV_Target
{
    float3 c = source.Sample(linearClamp, i.uv).rgb + bloom.Sample(linearClamp, i.uv).rgb * bloomStrength;
    c *= exposure;
    c = saturate(c * (2.51 * c + 0.03) / (c * (2.43 * c + 0.59) + 0.14));  // ACES curve (Narkowicz fit)
    const float2 edge = i.uv - 0.5;
    return float4(c * (1 - dot(edge, edge) * 0.35), 1);
}
