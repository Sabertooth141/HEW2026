Texture2D tex : register(t0);
SamplerState samp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float2 local : TEXCOORD1;
    float2 world : TEXCOORD2;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 params : TEXCOORD3; // erosion, erosion edge, edge fade, additive
    nointerpolation float4 clipPlane : TEXCOORD4; // normal.xy, distance, fade width
    nointerpolation float4 misc : TEXCOORD5; // seed, noise scale, shape
};

float Hash(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

// smooth 0..1 value noise
float ValueNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0f - 2.0f * f);

    float a = Hash(i);
    float b = Hash(i + float2(1.0f, 0.0f));
    float c = Hash(i + float2(0.0f, 1.0f));
    float d = Hash(i + float2(1.0f, 1.0f));

    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float4 main(VSOut input) : SV_TARGET
{
    float erosion = input.params.x;
    float erosionEdge = max(input.params.y, 0.001f);
    float edgeFade = input.params.z;
    float additive = input.params.w;
    float seed = input.misc.x;
    float noiseScale = input.misc.y;
    bool isCircle = input.misc.z > 0.5f;

    // straight alpha from the texture and the particle color
    float4 color = tex.Sample(samp, input.uv) * input.color;

    // ---- shape mask ----
    float mask = 1.0f;
    if (isCircle)
    {
        float dist = length(input.local);
        float aa = max(fwidth(dist), 0.0001f); // antialiased rim even with edgeFade = 0
        float inner = 1.0f - edgeFade;
        mask = 1.0f - smoothstep(min(inner, 1.0f - aa), 1.0f, dist);
    }
    else if (edgeFade > 0.0f)
    {
        // fade every edge; the corners get both fades, so they reach 0 first
        float2 fromEdge = saturate((1.0f - abs(input.local)) / edgeFade);
        mask = fromEdge.x * fromEdge.y;
    }

    // ---- erosion: a noise threshold that eats the particle as erosion goes 0 -> 1 ----
    float erode = 1.0f;
    if (erosion > 0.0f)
    {
        float2 p = input.local * noiseScale + seed * float2(37.1f, 17.7f);
        float n = ValueNoise(p) * 0.65f + ValueNoise(p * 2.03f + 11.0f) * 0.35f;

        // weight by the shape so the outside erodes before the middle
        n *= lerp(0.6f, 1.0f, mask);

        // erosion 0 keeps everything, erosion 1 removes everything
        float threshold = erosion * (1.0f + erosionEdge) - erosionEdge;
        erode = saturate((n - threshold) / erosionEdge);
    }

    // ---- surface fade: hide the part that sank into the collider it landed on ----
    float surface = 1.0f;
    if (input.clipPlane.w > 0.0f)
    {
        float aboveSurface = dot(input.clipPlane.xy, input.world) - input.clipPlane.z;
        surface = saturate(aboveSurface / input.clipPlane.w);
    }

    float alpha = color.a * mask * erode * surface;
    clip(alpha - 0.002f);

    // premultiplied output. Writing less alpha makes it more additive:
    // result = src.rgb + dst.rgb * (1 - alpha * (1 - additive))
    return float4(color.rgb * alpha, alpha * (1.0f - additive));
}
