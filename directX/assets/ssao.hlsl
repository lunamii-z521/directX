static const uint MAX_SAMPLES = 32; // tips: make sure it agrees with cpp

Texture2D g_textures[] : register(t0);
SamplerState g_sampler : register(s0);

cbuffer SSAOConstants : register(b0)
{
    matrix g_view;
    matrix g_projection;

    uint g_frameIndex;
    uint g_sampleCount;
    float g_radius;
    float g_bias;

    float g_power;
    float g_intensity;
    float2 g_padding;

    float4 g_samples[MAX_SAMPLES];
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
};

VSOutput VSMain(uint vertexID : SV_VertexID)
{
    VSOutput output;

    output.uv = float2(
        (vertexID << 1) & 2,
        vertexID & 2
    );

    float2 clipSpaceUV =
        output.uv * float2(2.0f, -2.0f)
        + float2(-1.0f, 1.0f);

    output.position = float4(clipSpaceUV, 0.0f, 1.0f);

    return output;
}

float Hash12(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.1031f);

    p3 += dot(p3, p3.yzx + 33.33f);

    return frac((p3.x + p3.y) * p3.z);
}

float4 PSMain(VSOutput input) : SV_Target
{
    uint baseIndex = 3 + g_frameIndex * 4;
    uint normalIndex = baseIndex + 1;
    uint positionIndex = baseIndex + 3;

    int2 pixel = int2(input.position.xy);
    uint width, height;
    g_textures[positionIndex].GetDimensions(width, height);

    float4 worldPosData = g_textures[positionIndex].Load(int3(pixel, 0));

    if (worldPosData.a < 0.5f)
        return float4(1, 1, 1, 1);

    float3 P_world = worldPosData.rgb;
    float3 P = mul(float4(P_world, 1.0f), g_view).xyz;

    float3 N_world = normalize(g_textures[normalIndex].Load(int3(pixel, 0)).rgb);
    float3 N = normalize(mul(N_world, (float3x3) g_view));

    float randomAngle = Hash12(float2(pixel)) * 6.28318530718f;
    float3 randomVector = float3(
        cos(randomAngle),
        sin(randomAngle),
        0.0f
    );
    float3 T = randomVector - N * dot(randomVector, N);

    // Handle a degenerate tangent.
    if (dot(T, T) < 0.0001f)
    {
        randomVector = abs(N.z) < 0.999f
            ? float3(0, 0, 1)
            : float3(0, 1, 0);
        T = randomVector - N * dot(randomVector, N); // make T & N perpendicular
    }
    T = normalize(T);
    float3 B = cross(N, T);

    float occlusion = 0.0f;
    [loop]
    for (uint i = 0; i < min(g_sampleCount, MAX_SAMPLES); ++i)
    {
        // Convert kernel sample into the surface's orientation.
        float3 sampleDir =
            T * g_samples[i].x +
            B * g_samples[i].y +
            N * g_samples[i].z;

        // Generate hypothetical position.
        float3 samplePos = P + sampleDir * g_radius;

        // 5. Project hypothetical position into camera space.
        float4 offsetClip = mul(
            float4(samplePos, 1.0f),
            g_projection
        );

        if (offsetClip.w <= 0.0f)
            continue;

        float3 offsetNDC = offsetClip.xyz / offsetClip.w;
        
        float2 sampleUV;
        sampleUV.x = offsetNDC.x * 0.5f + 0.5f;
        sampleUV.y = -offsetNDC.y * 0.5f + 0.5f;

        // Outside screen or camera depth range.
        if (sampleUV.x < 0.0f || sampleUV.x >= 1.0f ||
            sampleUV.y < 0.0f || sampleUV.y >= 1.0f ||
            offsetNDC.z < 0.0f || offsetNDC.z > 1.0f)
        {
            continue;
        }

        // Retrieve actual geometry at projected screen position.
        int2 samplePixel = int2(sampleUV * float2(width, height));
        float4 sceneWorldPos = g_textures[positionIndex].Load(int3(samplePixel, 0));
        if (sceneWorldPos.a < 0.5f)
            continue;

        // Convert actual scene position to view space.
        float3 scenePos = mul(
            float4(sceneWorldPos.rgb, 1.0f),
            g_view
        ).xyz;

        // Compare actual geometry depth with hypothetical sample depth.
        float sampleDepth = samplePos.z;
        float sceneDepth = scenePos.z;
        float rangeWeight = smoothstep(
            0.0f,
            1.0f,
            g_radius / max(abs(P.z - sceneDepth), 0.0001f)
        );

        if (sceneDepth < sampleDepth - g_bias)
        {
            occlusion += rangeWeight;
        }
    }

    // Convert occlusion count into an AO value.
    float sampleCount = max((float) min(g_sampleCount, MAX_SAMPLES), 1.0f);
    float occlusionFactor = occlusion / sampleCount;
    float ao = 1.0f - occlusionFactor * g_intensity;
    ao = pow(saturate(ao), g_power);

    return float4(ao, ao, ao, 1.0f);
}