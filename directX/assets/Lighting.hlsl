static const float PI = 3.14159265359f;

float DistributionGGX(float3 N, float3 H, float roughness)
{
    float r = clamp(roughness, 0.04f, 1.0f);

    float alpha = r * r;
    float alpha2 = alpha * alpha;

    float NdotH = saturate(dot(N, H));

    float denom = NdotH * NdotH * (alpha2 - 1.0f) + 1.0f;

    return alpha2 / max(
        PI * denom * denom,
        1e-7f
    );
}
float3 FresnelSchlick(float cosTheta, float3 F0)
{
    float x = 1.0f - saturate(cosTheta);

    float factor = x * x * x * x * x;

    return F0 + (1.0f - F0) * factor;
}
float GeometrySmithGGX(float NdotV, float NdotL, float roughness)
{
    float r = clamp(roughness, 0.04f, 1.0f);

    float alpha = r * r;
    float alpha2 = alpha * alpha;

    float nv = saturate(NdotV);
    float nl = saturate(NdotL);

    float termV = nl * sqrt(
        max(alpha2 + (1.0f - alpha2) * nv * nv, 1e-7f)
    );

    float termL = nv * sqrt(
        max(alpha2 + (1.0f - alpha2) * nl * nl, 1e-7f)
    );

    float denom = termV + termL;

    return (2.0f * nv * nl) / max(denom, 1e-6f);
}
float3 EvaluateDirectPBR(
    float3 P,
    float3 N,
    float3 V,
    float3 albedo,
    float  metallic,
    float  roughness,
    float3 lightPosition,
    float3 lightColor,
    float  lightIntensity
)
{
    float3 toLight = lightPosition - P;
    float distanceSquared = dot(toLight, toLight);
    if (distanceSquared < 1e-6f)
        return 0.0f;

    float3 L = toLight * rsqrt(distanceSquared);

    float3 Li = lightColor * lightIntensity / distanceSquared;

    float NdotL = saturate(dot(N, L));
    float NdotV = saturate(dot(N, V));

    if (NdotL <= 0.0f || NdotV <= 0.0f)
        return 0.0f;

    float3 halfVector = V + L;
    float halfLengthSquared = dot(halfVector, halfVector);

    if (halfLengthSquared < 1e-6f)
        return 0.0f;

    float3 H = halfVector * rsqrt(halfLengthSquared);
    float VdotH = saturate(dot(V, H));


    float D = DistributionGGX(N, H, roughness);
    float G = GeometrySmithGGX(NdotV, NdotL, roughness);
    
    float3 F0 = lerp(
        float3(0.04f, 0.04f, 0.04f),
        albedo,
        metallic
    );
    float3 F = FresnelSchlick(VdotH, F0);

    float denominator = max(
        4.0f * NdotV * NdotL,
        1e-5f
    );

    float3 specularBRDF = (D * G * F) / denominator;

    
    float3 kD = (1.0f - F) * (1.0f - metallic);
    float3 diffuseBRDF = kD * albedo / PI;

    return (diffuseBRDF + specularBRDF) * Li * NdotL;
}

Texture2D g_textures[] : register(t0);
SamplerState g_sampler : register(s0);

cbuffer LightingConstants : register(b0)
{
    float4 g_lightPosition;
    float4 g_viewPosition;
    float4 g_lightColorIntensity;

    uint g_frameIndex;
    uint g_ssaoMapIndex;
    uint3 g_padding;

    float4 g_lightDirection;
    matrix g_lightViewProj;

    uint g_shadowMapIndex;
    uint2 g_shadowPadding;
};

float CalculateShadow(float3 worldPosition)
{
    // World space -> light clip space.
    float4 lightClip = mul(
        float4(worldPosition, 1.0f),
        g_lightViewProj
    );

    if (lightClip.w <= 0.0f)
        return 1.0f;

    // Perspective divide.
    float3 lightNDC = lightClip.xyz / lightClip.w;

    // Check whether the fragment is inside the light frustum.
    if (lightNDC.x < -1.0f || lightNDC.x > 1.0f ||
        lightNDC.y < -1.0f || lightNDC.y > 1.0f ||
        lightNDC.z < 0.0f || lightNDC.z > 1.0f)
    {
        return 1.0f;
    }

    // NDC -> shadow-map UV.
    float2 shadowUV;
    shadowUV.x = lightNDC.x * 0.5f + 0.5f;
    shadowUV.y = 0.5f - lightNDC.y * 0.5f;

    uint width, height;
    g_textures[g_shadowMapIndex].GetDimensions(width, height);

    // UV -> integer texel coordinates.
    int2 shadowPixel = int2(
        shadowUV * float2(width, height)
    );

    shadowPixel = clamp(
        shadowPixel,
        int2(0, 0),
        int2(width - 1, height - 1)
    );

    float storedDepth = g_textures[g_shadowMapIndex].Load(int3(shadowPixel, 0)).r;

    float bias = 0.001f;
    return (lightNDC.z - bias <= storedDepth)
        ? 1.0f
        : 0.0f;
}

struct PSInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
};

PSInput VSMain(uint vertexID : SV_VertexID)
{
    PSInput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    float2 clipSpaceUV = output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
    output.position = float4(clipSpaceUV, 0.0f, 1.0f);
    return output;
}

float4 PSMain(PSInput input) : SV_Target
{
    uint baseIndex = 3 + (g_frameIndex * 4); // make sure it aligns with cpp-side constants
    int2 pixel = int2(input.position.xy);

    float4 albedoMap = g_textures[baseIndex + 0].Sample(g_sampler, input.uv);
    float4 normalMap = g_textures[baseIndex + 1].Sample(g_sampler, input.uv);
    float3 ormMap = g_textures[baseIndex + 2].Sample(g_sampler, input.uv).rgb;
    float4 worldPosMap = g_textures[baseIndex + 3].Sample(g_sampler, input.uv);

    if (worldPosMap.a < 0.5f)
        return float4(0.28f, 0.48f, 0.78f, 1.0f);
    
    float3 P = worldPosMap.rgb;
    float3 N = normalize(normalMap.rgb);
    float3 V = normalize(g_viewPosition.xyz - P);
    float3 albedo = albedoMap.rgb;
    float ao = saturate(ormMap.r);
    float roughness = clamp(ormMap.g, 0.04f, 1.0f);
    float metallic = saturate(ormMap.b);
    
    float3 directLighting = EvaluateDirectPBR(
        P, N, V,
        albedo, metallic, roughness,
        g_lightPosition.xyz,
        g_lightColorIntensity.rgb,
        g_lightColorIntensity.a
    );
    float shadow = CalculateShadow(P);
    directLighting *= shadow;
    
    float ssao = g_textures[g_ssaoMapIndex].Load(int3(pixel, 0)).r;
    float combinedAO = ao * ssao;
    float3 ambientLighting = 0.05f * albedo * combinedAO;
    
    float3 finalColor = directLighting + ambientLighting;
    
    return float4(finalColor, 1.0f);
}