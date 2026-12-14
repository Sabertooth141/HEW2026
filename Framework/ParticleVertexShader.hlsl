cbuffer ParticleTransforms : register(b0)
{
    matrix view;
    matrix projection;
}

struct VSIn
{
    float2 corner : CORNER; // -0.5..0.5
    float4 posAxisX : IPOSAXIS; // xy: position, zw: X axis (scaled)
    float4 axisYSeed : IAXISY; // xy: Y axis (scaled), z: seed, w: noise scale
    float4 color : ICOLOR;
    float4 uvRect : IUVRECT; // xy: offset, zw: scale
    float4 params : IPARAMS; // erosion, erosion edge, edge fade, additive
    float4 clipPlane : ICLIP; // normal.xy, distance, fade width
    float4 extra : IEXTRA; // x: shape
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float2 local : TEXCOORD1; // -1..1 across the particle
    float2 world : TEXCOORD2;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 params : TEXCOORD3;
    nointerpolation float4 clipPlane : TEXCOORD4;
    nointerpolation float4 misc : TEXCOORD5; // x: seed, y: noise scale, z: shape
};

VSOut main(VSIn input)
{
    VSOut output;

    // the CPU already folded size, rotation, stretch and spread into the two axes
    float2 world = input.posAxisX.xy
        + input.corner.x * input.posAxisX.zw
        + input.corner.y * input.axisYSeed.xy;

    float4 position = float4(world, 0.5f, 1.0f);
    position = mul(position, view);
    position = mul(position, projection);
    output.pos = position;

    // +y is up in the world but v grows downward in the texture
    float2 uv01 = float2(input.corner.x + 0.5f, 0.5f - input.corner.y);
    output.uv = input.uvRect.xy + uv01 * input.uvRect.zw;
    output.local = input.corner * 2.0f;
    output.world = world;

    output.color = input.color;
    output.params = input.params;
    output.clipPlane = input.clipPlane;
    output.misc = float4(input.axisYSeed.z, input.axisYSeed.w, input.extra.x, 0.0f);

    return output;
}
