cbuffer ObjectConstants : register(b0)
{
    matrix g_model;
    uint g_diffuseIndex;
    uint g_normalIndex;
    uint g_materialORMIndex;
    uint padding;
};
cbuffer FrameConstants : register(b1)
{
    matrix g_vp;
    float4 g_lightPosition;
    float4 g_viewPosition;
};

Texture2D g_textures[] : register(t0);
SamplerState g_sampler : register(s0);

struct VSInput
{
    float3 position : POSITION;
    float2 uv : TEXCOORD;
    float3 normal : NORMAL;
    float3 tangent : TANGENT;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
    float3 fragPos : FRAGPOS;
    
    float3 tangent : TANGENT;
    float3 bitangent : BITANGENT;
    float3 normal : NORMAL;
};

struct PSOutput
{
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 material : SV_Target2;
    float4 worldPos : SV_Target3;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    
    float4 worldPos = mul(float4(input.position, 1.0f), g_model);
    output.position = mul(worldPos, g_vp);
    
    output.fragPos = worldPos.xyz;
    output.uv = input.uv;
    
    output.normal = normalize(mul(input.normal, (float3x3) g_model));
    output.tangent = normalize(mul(input.tangent, (float3x3) g_model));
    output.bitangent = normalize(cross(output.normal, output.tangent));
    
    return output;
}

PSOutput PSMain(PSInput input) : SV_Target
{
    PSOutput output;
    
    float4 diffMap = g_textures[g_diffuseIndex].Sample(g_sampler, input.uv);
    float3 normMap = g_textures[g_normalIndex].Sample(g_sampler, input.uv).rgb;
    float3 ormMap = g_textures[g_materialORMIndex].Sample(g_sampler, input.uv).rgb;

    float3 T = normalize(input.tangent);
    float3 B = normalize(input.bitangent);
    float3 N = normalize(input.normal);
    float3x3 TBN = float3x3(T, B, N);
    
    float3 localNormal = normMap * 2.0f - 1.0f;
    float3 worldNormal = normalize(mul(localNormal, TBN));
    
    output.albedo = diffMap;
    output.normal = float4(worldNormal, 1.0f);
    output.material = float4(
        ormMap.r, // ambient occlusion
        ormMap.g, // roughness
        ormMap.b, // metallic
    1.0f);
    
    //output.albedo = float4(0.82f, 0.82f, 0.82f, 1.0f);
    //output.normal = float4(N, 1.0f);
    //output.material = float4(1.0f, 0.3f, 0.85f, 1.0f);
    output.worldPos = float4(input.fragPos, 1.0f);
   
    return output;
}