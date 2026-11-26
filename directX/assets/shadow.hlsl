cbuffer ObjectConstants : register(b0)
{
    matrix g_model;
    uint g_diffuseIndex;
    uint g_normalIndex;
    uint g_materialORMIndex;
    uint padding;
};

cbuffer ShadowFrameConstants : register(b1)
{
    matrix g_lightViewProj;
};

struct VSInput
{
    float3 position : POSITION;
};

float4 VSMain(VSInput input) : SV_POSITION
{
    float4 worldPos = mul(
        float4(input.position, 1.0f),
        g_model
    );

    return mul(worldPos, g_lightViewProj);
}
