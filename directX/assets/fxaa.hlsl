Texture2D g_textures[] : register(t0);
SamplerState g_linearClampSampler : register(s0);

cbuffer FXAAConstants : register(b0)
{
    uint g_sceneColorIndex;
    float2 g_inverseScreenSize;
    float g_padding;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(uint vertexID : SV_VertexID)
{
    VSOutput output;

    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(
        uv.x * 2.0f - 1.0f,
        1.0f - uv.y * 2.0f,
        0.0f, 1.0f
    );
    output.uv = uv;

    return output;
}

float GetLuminance(float3 color)
{
    return dot(
        color,
        float3(0.299f, 0.587f, 0.114f)
    );
}

float4 PSMain(VSOutput input) : SV_TARGET
{
    Texture2D sceneColor = g_textures[g_sceneColorIndex];

    float2 uv = input.uv;

    // Sample center and four diagonal neighbors.
    float3 rgbM = sceneColor.SampleLevel(g_linearClampSampler, 
        uv, 0).rgb;
    float3 rgbNW = sceneColor.SampleLevel(g_linearClampSampler, 
        uv + float2(-1.0f, -1.0f) * g_inverseScreenSize, 0).rgb;
    float3 rgbNE = sceneColor.SampleLevel(g_linearClampSampler, 
        uv + float2(1.0f, -1.0f)  * g_inverseScreenSize, 0).rgb;
    float3 rgbSW = sceneColor.SampleLevel(g_linearClampSampler,
        uv + float2(-1.0f, 1.0f)  * g_inverseScreenSize, 0).rgb;
    float3 rgbSE = sceneColor.SampleLevel(g_linearClampSampler, 
        uv + float2(1.0f, 1.0f)   * g_inverseScreenSize, 0).rgb;

    float lumaM  = GetLuminance(rgbM);
    float lumaNW = GetLuminance(rgbNW);
    float lumaNE = GetLuminance(rgbNE);
    float lumaSW = GetLuminance(rgbSW);
    float lumaSE = GetLuminance(rgbSE);

    // Determine local luminance range.
    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));

    // Estimate edge direction.
    float2 direction;

    direction.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    direction.y = ((lumaNW + lumaSW) - (lumaNE + lumaSE));

    // Reduce instability in low-contrast regions.

    float directionReduce = max(
        (lumaNW + lumaNE + lumaSW + lumaSE)
            * (0.25f / 8.0f),
        1.0f / 128.0f
    );

    float inverseDirectionMinimum =
        1.0f / (
            min(abs(direction.x), abs(direction.y))
            + directionReduce
        );

    direction = clamp(
        direction * inverseDirectionMinimum,
        float2(-8.0f, -8.0f),
        float2(8.0f, 8.0f)
    );

    direction *= g_inverseScreenSize;

    // First filtering candidate: two samples.

    float3 rgbA = 0.5f * (
        sceneColor.SampleLevel(
            g_linearClampSampler,
            uv + direction * (1.0f / 3.0f - 0.5f),
            0
        ).rgb
        +
        sceneColor.SampleLevel(
            g_linearClampSampler,
            uv + direction * (2.0f / 3.0f - 0.5f),
            0
        ).rgb
    );

    // Second filtering candidate: four samples.

    float3 rgbB = rgbA * 0.5f + 0.25f * (
        sceneColor.SampleLevel(
            g_linearClampSampler,
            uv + direction * -0.5f,
            0
        ).rgb
        +
        sceneColor.SampleLevel(
            g_linearClampSampler,
            uv + direction * 0.5f,
            0
        ).rgb
    );

    float lumaB = GetLuminance(rgbB);

    // Reject excessive filtering if it moves outside
    // the original neighborhood's luminance range.

    float3 finalColor = (
        lumaB < lumaMin || lumaB > lumaMax
    ) ? rgbA : rgbB;

    return float4(finalColor, 1.0f);
}
