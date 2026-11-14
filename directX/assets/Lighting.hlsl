Texture2D g_textures[] : register(t0);
SamplerState g_sampler : register(s0);

cbuffer LightingConstants : register(b0)
{
    float4 g_lightPosition;
    float4 g_viewPosition;
    uint g_frameIndex;
    uint3 g_padding;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
};

PSInput VSFullScreen(uint vertexID : SV_VertexID)
{
    PSInput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

float4 PSLighting(PSInput input) : SV_Target
{
    uint baseIndex = 3 + (g_frameIndex * 3);
    
    float4 albedo = g_textures[baseIndex + 0].Sample(g_sampler, input.uv);
    float4 normalSample = g_textures[baseIndex + 1].Sample(g_sampler, input.uv);
    float specularMap = g_textures[baseIndex + 2].Sample(g_sampler, input.uv).r; 

    if (albedo.a == 0.0f)
        return float4(albedo.rgb, 1.0f);

    float3 N = normalize(normalSample.rgb * 2.0f - 1.0f);
    float3 L = normalize(g_lightPosition.xyz);
    float3 V = normalize(g_viewPosition.xyz);

    float3 ambient = 0.15f * albedo.rgb;

    float diff = max(dot(N, L), 0.0f);
    float3 diffuse = diff * albedo.rgb;

    float3 specular = float3(0, 0, 0);
    if (diff > 0.0f)
    {
        float3 H = normalize(L + V);
        float specAngle = max(dot(N, H), 0.0f);
        float specularStrength = 0.5f;
        float shininess = 32.0f;
        
        specular = specularStrength * pow(specAngle, shininess) * specularMap * float3(1.0f, 1.0f, 1.0f);
    }

    float3 finalColor = ambient + diffuse + specular;
    return float4(finalColor, 1.0f);
}