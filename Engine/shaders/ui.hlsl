Texture2D<float> fontAtlas : register(t0);
SamplerState linearClamp : register(s1);

struct Vertex
{
    float4 position : SV_Position;
    float2 uv : UV;
    float4 color : COLOR;
};

Vertex VSMain(float2 position : POSITION, float2 uv : UV, float4 color : COLOR)
{
    Vertex o;
    o.position = float4(position, 0, 1);
    o.uv = uv;
    o.color = float4(pow(abs(color.rgb), 2.2), color.a);
    return o;
}

float4 PSMain(Vertex i) : SV_Target
{
    return float4(i.color.rgb, i.color.a * fontAtlas.Sample(linearClamp, i.uv));
}
