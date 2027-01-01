#include "common.hlsli"

Texture2D<float> shadowMap : register(t0);
Texture2D colorTexture : register(t1);
Texture2D normalTexture : register(t2);
Texture2D surfaceTexture : register(t3);
Texture2D emissiveTexture : register(t4);
SamplerComparisonState shadowSampler : register(s0);
SamplerState materialSampler : register(s2);

struct VertexIn
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : UV;
    float4 vertexColor : VERTEXCOLOR;
    float4 row0 : WORLD0;
    float4 row1 : WORLD1;
    float4 row2 : WORLD2;
    float4 row3 : WORLD3;
    float4 color : COLOR;
    float4 material : MATERIAL;  // roughness, metallic, tiling, checker
    float4 glow : GLOW;
    float4 detail : DETAIL;  // normal strength, alpha cutoff
};

struct PixelIn
{
    float4 position : SV_Position;
    float3 world : WORLD;
    float3 normal : NORMAL;
    float2 uv : UV;
    float4 color : COLOR;
    nointerpolation float4 material : MATERIAL;
    nointerpolation float3 glow : GLOW;
    nointerpolation float2 detail : DETAIL;
};

PixelIn VSMain(VertexIn v)
{
    PixelIn o;
    const float4 world = mul(float4(v.position, 1), float4x4(v.row0, v.row1, v.row2, v.row3));
    o.position = mul(world, viewProj);
    o.world = world.xyz;
    // Dividing by the squared scale keeps normals correct on stretched objects.
    o.normal = v.normal.x * v.row0.xyz / dot(v.row0.xyz, v.row0.xyz)
             + v.normal.y * v.row1.xyz / dot(v.row1.xyz, v.row1.xyz)
             + v.normal.z * v.row2.xyz / dot(v.row2.xyz, v.row2.xyz);
    o.uv = v.uv;
    o.color = float4(pow(abs(v.color.rgb), 2.2), v.color.a) * v.vertexColor;
    o.material = v.material;
    o.glow = v.glow.rgb;
    o.detail = v.detail.xy;
    return o;
}

struct ShadowIn
{
    float4 position : SV_Position;
    float2 uv : UV;
    float alpha : ALPHA;
    nointerpolation float cutoff : CUTOFF;
};

ShadowIn VSShadow(VertexIn v)
{
    ShadowIn o;
    o.position = mul(mul(float4(v.position, 1), float4x4(v.row0, v.row1, v.row2, v.row3)), lightViewProj);
    o.uv = v.uv;
    o.alpha = v.color.a * v.vertexColor.a;
    o.cutoff = v.detail.y;
    return o;
}

void PSMaskedShadow(ShadowIn i)
{
    clip(i.alpha * colorTexture.Sample(materialSampler, i.uv).a - i.cutoff);
}

float sunVisibility(float3 world, float3 normal)
{
    const float3 p = mul(float4(world + normal * 0.05, 1), lightViewProj).xyz;
    const float2 uv = p.xy * float2(0.5, -0.5) + 0.5;
    const bool outside = any(uv < 0) || any(uv > 1) || p.z > 1;

    float width, height;
    shadowMap.GetDimensions(width, height);
    float lit = 0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(x, y) / width, p.z - 0.0005);
    return outside ? 1 : lit / 9;
}

float3 shade(float3 n, float3 v, float3 l, float3 albedo, float roughness, float metallic)
{
    const float3 h = normalize(l + v);
    const float nl = saturate(dot(n, l)), nv = saturate(dot(n, v)) + 1e-4;
    const float nh = saturate(dot(n, h)), lh = saturate(dot(l, h));
    const float a2 = pow(roughness, 4);
    const float d = nh * nh * (a2 - 1) + 1;
    const float k = (roughness + 1) * (roughness + 1) / 8;
    const float visibility = 0.25 / ((nl * (1 - k) + k) * (nv * (1 - k) + k));
    const float3 f0 = lerp(0.04, albedo, metallic);
    const float3 fresnel = f0 + (1 - f0) * pow(1 - lh, 5);
    const float3 diffuse = albedo * (1 - metallic) * (1 - fresnel);
    return (diffuse + fresnel * (a2 / (d * d)) * visibility) * nl;
}

float2 boxMap(float3 world, float3 normal)
{
    const float3 side = abs(normal);
    if (side.y > max(side.x, side.z)) return float2(world.x, -world.z);
    return side.x > side.z ? float2(world.z, -world.y) : float2(world.x, -world.y);
}

// Builds the surface's texture axes from screen-space changes, so meshes need no stored tangents.
float3 applyNormalMap(float3 n, float3 world, float2 uv, float strength)
{
    float3 map = normalTexture.Sample(materialSampler, uv).xyz * 2 - 1;
    map.xy *= strength;
    const float3 dx = ddx(world), dy = ddy(world);
    const float2 uvX = ddx(uv), uvY = ddy(uv);
    const float3 crossY = cross(dy, n), crossX = cross(n, dx);
    const float facing = dot(dx, crossY) < 0 ? -1 : 1;
    const float3 right = (crossY * uvX.x + crossX * uvY.x) * facing;
    const float3 down = (crossY * uvX.y + crossX * uvY.y) * facing;
    const float scale = rsqrt(max(max(dot(right, right), dot(down, down)), 1e-20));
    return normalize(right * scale * map.x - down * scale * map.y + n * max(map.z, 0.05));
}

float4 shadePixel(PixelIn i, bool front, float2 uv, float4 texel)
{
    float3 n = normalize(i.normal) * (front ? 1 : -1);
    const float3 toCamera = cameraPos.xyz - i.world;
    const float viewDistance = length(toCamera);
    const float3 v = toCamera / viewDistance;
    const float3 surface = surfaceTexture.Sample(materialSampler, uv).rgb;
    const float roughness = clamp(i.material.x * surface.g, 0.08, 1);
    const float metallic = i.material.y * surface.b;

    float3 albedo = i.color.rgb * texel.rgb;
    if (i.material.w > 0 && n.y > 0.5)
    {
        const float2 cell = floor(i.world.xz);
        albedo *= 1 - i.material.w * frac((cell.x + cell.y) * 0.5) * 2;
    }
    const float3 flatNormal = n;
    float3 mapped = applyNormalMap(n, i.world, uv, i.detail.x);
    // Detail that faces away from the camera would glow at its edges, so turn it back.
    mapped = normalize(mapped + v * max(0.1 - dot(mapped, v), 0));
    n = i.detail.x > 0 ? mapped : n;

    const float3 skyLight = lerp(skyBottom.rgb, lerp(skyHorizon.rgb, skyTop.rgb, 0.5), n.y * 0.5 + 0.5);
    const float3 ambient = lerp(dot(skyLight, float3(0.21, 0.72, 0.07)), skyLight, 0.45);
    float3 color = albedo * ambient * params.y;
    const float rim = pow(1 - saturate(dot(n, v)), 5) * (1 - roughness * 0.7);
    color += skyColor(reflect(-v, n)) * lerp(0.04 + rim * 0.4, albedo, metallic) * params.y;

    [branch] if (dot(n, sunDirection.xyz) > 0)
        color += shade(n, v, sunDirection.xyz, albedo, roughness, metallic) * sunColor.rgb * sunVisibility(i.world, flatNormal);

    [loop] for (int index = 0; index < (int)params.w; ++index)
    {
        const float3 toLight = lightPosition[index].xyz - i.world;
        const float distance = length(toLight);
        const float fade = saturate(1 - distance / lightPosition[index].w);
        [branch] if (fade > 0)
            color += shade(n, v, toLight / max(distance, 1e-3), albedo, roughness, metallic) * lightColor[index].rgb * fade * fade;
    }

    color += i.glow * emissiveTexture.Sample(materialSampler, uv).rgb;
    const float fog = 1 - exp(-viewDistance * params.x);
    return float4(lerp(color, skyColor(-v), fog), 1);
}

float4 PSMain(PixelIn i, bool front : SV_IsFrontFace) : SV_Target
{
    const float2 uv = i.material.z > 0 ? boxMap(i.world, i.normal) * i.material.z : i.uv;
    return shadePixel(i, front, uv, colorTexture.Sample(materialSampler, uv));
}

float4 PSMasked(PixelIn i, bool front : SV_IsFrontFace) : SV_Target
{
    const float2 uv = i.material.z > 0 ? boxMap(i.world, i.normal) * i.material.z : i.uv;
    const float4 texel = colorTexture.Sample(materialSampler, uv);
    clip(i.color.a * texel.a - i.detail.y);
    return shadePixel(i, front, uv, texel);
}
