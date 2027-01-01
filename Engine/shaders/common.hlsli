// Per-frame constants. Must match FrameConstants in Renderer.cpp.
cbuffer Frame : register(b0)
{
    row_major float4x4 viewProj;
    row_major float4x4 lightViewProj;
    row_major float4x4 inverseViewProj;
    float4 cameraPos;
    float4 sunDirection;
    float4 sunColor;
    float4 skyTop;
    float4 skyHorizon;
    float4 skyBottom;
    float4 params;         // fog density, ambient strength, time, point light count
    float4 lightPosition[16];  // xyz, radius
    float4 lightColor[16];
};

float3 skyColor(float3 dir)
{
    return dir.y > 0 ? lerp(skyHorizon.rgb, skyTop.rgb, pow(saturate(dir.y), 0.55))
                     : lerp(skyHorizon.rgb, skyBottom.rgb, pow(saturate(-dir.y), 0.45));
}

void fullscreenTriangle(uint id, out float2 uv, out float4 position)
{
    uv = float2((id << 1) & 2, id & 2);
    position = float4(uv * float2(2, -2) + float2(-1, 1), 1, 1);
}
