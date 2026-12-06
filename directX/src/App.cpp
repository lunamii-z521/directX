#include "pch.h"
#include <cmath>

#include "core/D3D12Context.h"
#include "core/D3D12VertexBuffer.h"
#include "core/D3D12IndexBuffer.h"
#include "core/D3D12Texture.h"
#include "core/D3D12SSAO.h"
#include "core/D3D12FXAA.h"

constexpr uint32_t WIDTH = 1280;
constexpr uint32_t HEIGHT = 720;
constexpr UINT SHADOW_MAP_SIZE = 2048;

D3D12Context context;
D3D12SSAO ssao;
D3D12FXAA fxaa;

static constexpr UINT CalculateConstantBufferSize(UINT byteSize) { return (byteSize + 255) & ~255; }
struct ObjectConstants
{
    XMMATRIX model;         // 64 bytes
    uint32_t albedoIndex;  // 4 bytes
    uint32_t normalIndex;   // 4 bytes
    uint32_t materialIndex; // 4 bytes

    uint32_t padding;       // 4 bytes (pads total size to 80 bytes)
};
struct ShadowFrameConstants
{
    XMMATRIX lightViewProj;
};
struct FrameConstants
{
    XMMATRIX viewProj;
    XMFLOAT4 lightPosition;
    XMFLOAT4 viewPosition;
};
struct LightingConstants
{
    XMFLOAT4 lightPosition;
    XMFLOAT4 viewPosition;
    XMFLOAT4 lightColorIntensity;

    uint32_t frameIndex;
    uint32_t ssaoIndex;
    uint32_t padding[3];

    XMFLOAT4 lightDirection;
    XMMATRIX lightViewProj;

    uint32_t shadowMapIndex;
    uint32_t shadowPadding[2];
};

static bool CompileShaderPair(
    const std::wstring& filename,
    const std::string& vsEntryPoint,
    const std::string& psEntryPoint,
    ComPtr<ID3DBlob>& outVSBlob,
    ComPtr<ID3DBlob>& outPSBlob)
{
    UINT compileFlags = D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES;
    #ifdef _DEBUG
    compileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
    #endif

    ComPtr<ID3DBlob> errorBlob;

    // 1. Compile Vertex Shader (vs_5_1)
    HRESULT hr = D3DCompileFromFile(
        filename.c_str(),
        nullptr,
        nullptr,
        vsEntryPoint.c_str(),
        "vs_5_1",
        compileFlags,
        0,
        &outVSBlob,
        &errorBlob
    );

    if (FAILED(hr))
    {
        if (errorBlob)
        {
            std::cout << "Vertex Shader Compilation Error (" << vsEntryPoint << "):\n"
                << static_cast<char*>(errorBlob->GetBufferPointer()) << std::endl;
        }
        return false;
    }

    // 2. Compile Pixel Shader (ps_5_1)
    hr = D3DCompileFromFile(
        filename.c_str(),
        nullptr,
        nullptr,
        psEntryPoint.c_str(),
        "ps_5_1",
        compileFlags,
        0,
        &outPSBlob,
        &errorBlob
    );

    if (FAILED(hr))
    {
        if (errorBlob)
            std::cout << "Pixel Shader Compilation Error (" << psEntryPoint << "):\n" << static_cast<char*>(errorBlob->GetBufferPointer()) << std::endl;
        return false;
    }

    return true;
}

int main()
{
    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* window = glfwCreateWindow(WIDTH, HEIGHT, "DirectX 12 Render Project", nullptr, nullptr);
    HWND hwnd = glfwGetWin32Window(window);

    #ifdef _DEBUG
    ComPtr<ID3D12Debug> debugController;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
        debugController->EnableDebugLayer();
    #endif
    context.Init(hwnd, WIDTH, HEIGHT);
    context.BeginFrame();

    float groundVertices[] = {
        -5.f, -0.501f,  5.f,   0.f, 0.f,   0.f, 1.f, 0.f,   1.f, 0.f, 0.f,
         5.f, -0.501f,  5.f,   1.f, 0.f,   0.f, 1.f, 0.f,   1.f, 0.f, 0.f,
         5.f, -0.501f, -5.f,   1.f, 1.f,   0.f, 1.f, 0.f,   1.f, 0.f, 0.f,
        -5.f, -0.501f, -5.f,   0.f, 1.f,   0.f, 1.f, 0.f,   1.f, 0.f, 0.f
    };
    uint32_t groundIndices[] = {
        0, 1, 2,
        0, 2, 3
    };
    float cubeVertices[] = {
        -0.5f,  0.5f, -0.5f,     0.0f, 0.0f,       0.0f,  0.0f, -1.0f,      1.0f,  0.0f,  0.0f, // 0
         0.5f,  0.5f, -0.5f,     1.0f, 0.0f,       0.0f,  0.0f, -1.0f,      1.0f,  0.0f,  0.0f, // 1
         0.5f, -0.5f, -0.5f,     1.0f, 1.0f,       0.0f,  0.0f, -1.0f,      1.0f,  0.0f,  0.0f, // 2
        -0.5f, -0.5f, -0.5f,     0.0f, 1.0f,       0.0f,  0.0f, -1.0f,      1.0f,  0.0f,  0.0f, // 3

         0.5f,  0.5f,  0.5f,     0.0f, 0.0f,       0.0f,  0.0f,  1.0f,     -1.0f,  0.0f,  0.0f, // 4
        -0.5f,  0.5f,  0.5f,     1.0f, 0.0f,       0.0f,  0.0f,  1.0f,     -1.0f,  0.0f,  0.0f, // 5
        -0.5f, -0.5f,  0.5f,     1.0f, 1.0f,       0.0f,  0.0f,  1.0f,     -1.0f,  0.0f,  0.0f, // 6
         0.5f, -0.5f,  0.5f,     0.0f, 1.0f,       0.0f,  0.0f,  1.0f,     -1.0f,  0.0f,  0.0f, // 7

        -0.5f,  0.5f,  0.5f,     0.0f, 0.0f,      -1.0f,  0.0f,  0.0f,      0.0f,  0.0f,  1.0f, // 8
        -0.5f,  0.5f, -0.5f,     1.0f, 0.0f,      -1.0f,  0.0f,  0.0f,      0.0f,  0.0f,  1.0f, // 9
        -0.5f, -0.5f, -0.5f,     1.0f, 1.0f,      -1.0f,  0.0f,  0.0f,      0.0f,  0.0f,  1.0f, // 10
        -0.5f, -0.5f,  0.5f,     0.0f, 1.0f,      -1.0f,  0.0f,  0.0f,      0.0f,  0.0f,  1.0f, // 11

         0.5f,  0.5f, -0.5f,     0.0f, 0.0f,       1.0f,  0.0f,  0.0f,      0.0f,  0.0f, -1.0f, // 12
         0.5f,  0.5f,  0.5f,     1.0f, 0.0f,       1.0f,  0.0f,  0.0f,      0.0f,  0.0f, -1.0f, // 13
         0.5f, -0.5f,  0.5f,     1.0f, 1.0f,       1.0f,  0.0f,  0.0f,      0.0f,  0.0f, -1.0f, // 14
         0.5f, -0.5f, -0.5f,     0.0f, 1.0f,       1.0f,  0.0f,  0.0f,      0.0f,  0.0f, -1.0f, // 15

         -0.5f,  0.5f,  0.5f,     0.0f, 0.0f,       0.0f,  1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 16
          0.5f,  0.5f,  0.5f,     1.0f, 0.0f,       0.0f,  1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 17
          0.5f,  0.5f, -0.5f,     1.0f, 1.0f,       0.0f,  1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 18
         -0.5f,  0.5f, -0.5f,     0.0f, 1.0f,       0.0f,  1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 19

         -0.5f, -0.5f, -0.5f,     0.0f, 0.0f,       0.0f, -1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 20
          0.5f, -0.5f, -0.5f,     1.0f, 0.0f,       0.0f, -1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 21
          0.5f, -0.5f,  0.5f,     1.0f, 1.0f,       0.0f, -1.0f,  0.0f,      1.0f,  0.0f,  0.0f, // 22
         -0.5f, -0.5f,  0.5f,     0.0f, 1.0f,       0.0f, -1.0f,  0.0f,      1.0f,  0.0f,  0.0f  // 23
    };
    uint32_t cubeIndices[] = {
        // Front Face
        0, 1, 2,  0, 2, 3,
        // Back Face
        4, 5, 6,  4, 6, 7,
        // Left Face
        8, 9, 10, 8, 10, 11,
        // Right Face
        12, 13, 14, 12, 14, 15,
        // Top Face
        16, 17, 18, 16, 18, 19,
        // Bottom Face
        20, 21, 22, 20, 22, 23
    };
    D3D12VertexBuffer_InputDesc inputDesc = {
        { "POSITION", DXGI_FORMAT_R32G32B32_FLOAT },
        { "TEXCOORD", DXGI_FORMAT_R32G32_FLOAT },
        { "NORMAL",   DXGI_FORMAT_R32G32B32_FLOAT },
        { "TANGENT",  DXGI_FORMAT_R32G32B32_FLOAT },
    };
    D3D12VertexBuffer groundVB(groundVertices, sizeof(groundVertices), inputDesc);
    D3D12IndexBuffer groundIB(groundIndices, sizeof(groundIndices));
    D3D12VertexBuffer vb(cubeVertices, sizeof(cubeVertices), inputDesc);
    D3D12IndexBuffer ib(cubeIndices, sizeof(cubeIndices));

    D3D12Texture brick_albedo("assets/brick/albedo.png");
    D3D12Texture brick_norm("assets/brick/normal.png");
    D3D12Texture brick_orm("assets/brick/orm.png");
    context.CreateSRV(brick_albedo.GetTextureResource().Get());
    context.CreateSRV(brick_norm.GetTextureResource().Get());
    context.CreateSRV(brick_orm.GetTextureResource().Get());

    context.CreateDSV(WIDTH, HEIGHT);
    context.CreateGBuffers(WIDTH, HEIGHT);
    context.CreateGBufferSRVs();

    context.CreateShadowMap(SHADOW_MAP_SIZE, SHADOW_MAP_SIZE);

    HRESULT hr{};

    ComPtr<ID3DBlob> shadowVS;
    {
        UINT compileFlags = D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES;
        #ifdef _DEBUG
        compileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
        #endif

        ComPtr<ID3DBlob> errorBlob;

        std::wstring filename{L"assets/shadow.hlsl"};
        const char* entry = "VSMain";

        HRESULT hr = D3DCompileFromFile(
            filename.c_str(),
            nullptr,
            nullptr,
            entry,
            "vs_5_1",
            compileFlags,
            0,
            &shadowVS,
            &errorBlob
        );

        if (FAILED(hr))
        {
            if (errorBlob)
            {
                std::cout << "Vertex Shader Compilation Error (" << entry << "):\n"
                    << static_cast<char*>(errorBlob->GetBufferPointer()) << std::endl;
            }
            return -1;
        }
    }
    ComPtr<ID3DBlob> gbufferVS, gbufferPS;
    if (!CompileShaderPair(L"assets/GBuffer.hlsl", "VSMain", "PSMain", gbufferVS, gbufferPS)) return -1;
    ComPtr<ID3DBlob> lightingVS, lightingPS;
    if (!CompileShaderPair(L"assets/Lighting.hlsl", "VSMain", "PSMain", lightingVS, lightingPS)) return -1;

    ComPtr<ID3DBlob> SSAOVS, SSAOPS;
    if (!CompileShaderPair(L"assets/ssao.hlsl", "VSMain", "PSMain", SSAOVS, SSAOPS)) return -1;
    ssao.Init(
        16,
        DXGI_FORMAT_R8_UNORM,
        WIDTH, HEIGHT,
        SSAOVS.Get(), SSAOPS.Get()
    );
    ComPtr<ID3DBlob> FXAAVS, FXAAPS;
    if (!CompileShaderPair(L"assets/fxaa.hlsl", "VSMain", "PSMain", FXAAVS, FXAAPS)) return -1;
    fxaa.Init(20, WIDTH, HEIGHT, FXAAVS.Get(), FXAAPS.Get());

    ComPtr<ID3D12RootSignature> geometryRootSig = {};
    {
        D3D12_DESCRIPTOR_RANGE srvRange = {};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = UINT_MAX; // Unbounded
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

        D3D12_ROOT_PARAMETER rootParams[3] = {};

        // 0: Object Constants (b0)
        rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        rootParams[0].Descriptor.ShaderRegister = 0;
        rootParams[0].Descriptor.RegisterSpace = 0;
        rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        // 1: Frame Constants (b1)
        rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        rootParams[1].Descriptor.ShaderRegister = 1;
        rootParams[1].Descriptor.RegisterSpace = 0;
        rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        // 2: Bindless Textures Table (t0...)
        rootParams[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParams[2].DescriptorTable.NumDescriptorRanges = 1;
        rootParams[2].DescriptorTable.pDescriptorRanges = &srvRange;
        rootParams[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
        samplerDesc.Filter = D3D12_FILTER_ANISOTROPIC;
        samplerDesc.MaxAnisotropy = 16;
        samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.ShaderRegister = 0; // s0
        samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc = {};
        rootSignatureDesc.NumParameters = 3;
        rootSignatureDesc.pParameters = rootParams;
        rootSignatureDesc.NumStaticSamplers = 1;
        rootSignatureDesc.pStaticSamplers = &samplerDesc;
        rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ComPtr<ID3DBlob> signatureBlob;
        ComPtr<ID3DBlob> errorBlob;
        HRESULT hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
        hr = context.GetDevice()->CreateRootSignature(
            0,
            signatureBlob->GetBufferPointer(),
            signatureBlob->GetBufferSize(),
            IID_PPV_ARGS(&geometryRootSig)
        );
        if (FAILED(hr))
        {
            if (errorBlob)
                std::cout << "Geometry Root Signature Error:\n" << static_cast<char*>(errorBlob->GetBufferPointer()) << std::endl;
            return -1;
        }
    }
    ComPtr<ID3D12RootSignature> lightingRootSig = {};
    {
        D3D12_DESCRIPTOR_RANGE srvRange = {};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = UINT_MAX; // Unbounded
        srvRange.BaseShaderRegister = 0;   // Matches register(t0)
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

        D3D12_ROOT_PARAMETER rootParams[2] = {};

        // 0: Object Constants (b0)
        rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        rootParams[0].Descriptor.ShaderRegister = 0;
        rootParams[0].Descriptor.RegisterSpace = 0;
        rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParams[1].DescriptorTable.NumDescriptorRanges = 1;
        rootParams[1].DescriptorTable.pDescriptorRanges = &srvRange;
        rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_STATIC_SAMPLER_DESC samplerDesc = {};
        samplerDesc.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.MipLODBias = 0.0f;
        samplerDesc.MaxAnisotropy = 1;
        samplerDesc.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        samplerDesc.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        samplerDesc.MinLOD = 0.0f;
        samplerDesc.MaxLOD = D3D12_FLOAT32_MAX;
        samplerDesc.ShaderRegister = 0;
        samplerDesc.RegisterSpace = 0;
        samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc = {};
        rootSignatureDesc.NumParameters = 2;
        rootSignatureDesc.pParameters = rootParams;
        rootSignatureDesc.NumStaticSamplers = 1;
        rootSignatureDesc.pStaticSamplers = &samplerDesc;
        rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ComPtr<ID3DBlob> signatureBlob;
        ComPtr<ID3DBlob> errorBlob;
        HRESULT hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);

        hr = context.GetDevice()->CreateRootSignature(
            0,
            signatureBlob->GetBufferPointer(),
            signatureBlob->GetBufferSize(),
            IID_PPV_ARGS(&lightingRootSig)
        );
        if (FAILED(hr))
        {
            if (errorBlob)
                std::cout << "Lighting Root Signature Error:\n" << static_cast<char*>(errorBlob->GetBufferPointer()) << std::endl;
            return -1;
        }
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC shadowPsoDesc = {};
    {
        const D3D12_INPUT_ELEMENT_DESC shadowInputElements[] = {
            {
                "POSITION",
                0,
                DXGI_FORMAT_R32G32B32_FLOAT,
                0,
                0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0
            }
        };

        shadowPsoDesc.pRootSignature = geometryRootSig.Get();
        shadowPsoDesc.VS = {shadowVS->GetBufferPointer(), shadowVS->GetBufferSize()};
        shadowPsoDesc.PS = {nullptr, 0};
        shadowPsoDesc.InputLayout = {shadowInputElements, _countof(shadowInputElements)};

        shadowPsoDesc.NumRenderTargets = 0;

        for (UINT i = 0; i < 8; ++i) \
            shadowPsoDesc.RTVFormats[i] = DXGI_FORMAT_UNKNOWN;

        shadowPsoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;

        shadowPsoDesc.RasterizerState =
            CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);

        // Valid depth-stencil defaults.
        shadowPsoDesc.DepthStencilState =
            CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);

        shadowPsoDesc.DepthStencilState.DepthEnable = TRUE;
        shadowPsoDesc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ALL;
        shadowPsoDesc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS;
        shadowPsoDesc.DepthStencilState.StencilEnable = FALSE;

        shadowPsoDesc.SampleDesc.Count = 1;
        shadowPsoDesc.SampleMask = UINT_MAX;
        shadowPsoDesc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    }
    ComPtr<ID3D12PipelineState> shadowPSO;
    hr = context.GetDevice()->CreateGraphicsPipelineState(&shadowPsoDesc, IID_PPV_ARGS(&shadowPSO));
    if (FAILED(hr)) std::cout << "failed creating shadow PSO!! Error code: " << std::hex << hr << '\n';
    D3D12_GRAPHICS_PIPELINE_STATE_DESC gbufferPsoDesc = {};
    {
        gbufferPsoDesc.pRootSignature = geometryRootSig.Get();
        gbufferPsoDesc.VS = {gbufferVS->GetBufferPointer(), gbufferVS->GetBufferSize()};
        gbufferPsoDesc.PS = {gbufferPS->GetBufferPointer(), gbufferPS->GetBufferSize()};
        gbufferPsoDesc.InputLayout = vb.GetInputDesc(); // Requires Position, UV, Normal, Tangent
        gbufferPsoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        gbufferPsoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        gbufferPsoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        gbufferPsoDesc.DepthStencilState.DepthEnable = TRUE;
        gbufferPsoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        gbufferPsoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        gbufferPsoDesc.DepthStencilState.StencilEnable = FALSE;
        gbufferPsoDesc.NumRenderTargets = 4;
        gbufferPsoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        gbufferPsoDesc.RTVFormats[1] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        gbufferPsoDesc.RTVFormats[2] = DXGI_FORMAT_R8G8B8A8_UNORM;
        gbufferPsoDesc.RTVFormats[3] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        gbufferPsoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        gbufferPsoDesc.SampleDesc.Count = 1;
        gbufferPsoDesc.SampleMask = UINT_MAX;
        gbufferPsoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    }
    ComPtr<ID3D12PipelineState> gbufferPSO;
    hr = context.GetDevice()->CreateGraphicsPipelineState(&gbufferPsoDesc, IID_PPV_ARGS(&gbufferPSO));
    if (FAILED(hr)) std::cout << "failed creating gbuffer PSO!! Error code: " << std::hex << hr << '\n';
    D3D12_GRAPHICS_PIPELINE_STATE_DESC lightingPsoDesc = {};
    {
        lightingPsoDesc.pRootSignature = lightingRootSig.Get();
        lightingPsoDesc.VS = {lightingVS->GetBufferPointer(), lightingVS->GetBufferSize()};
        lightingPsoDesc.PS = {lightingPS->GetBufferPointer(), lightingPS->GetBufferSize()};
        lightingPsoDesc.InputLayout = {nullptr, 0}; // No vertex buffer needed!
        lightingPsoDesc.NumRenderTargets = 1;       // Drawing to swap chain back buffer
        lightingPsoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        for (UINT i = 1; i < 8; ++i)
            lightingPsoDesc.RTVFormats[i] = DXGI_FORMAT_UNKNOWN;
        lightingPsoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN; // No depth testing for fullscreen quad
        lightingPsoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
        lightingPsoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
        lightingPsoDesc.DepthStencilState.DepthEnable = FALSE;
        lightingPsoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        lightingPsoDesc.DepthStencilState.StencilEnable = FALSE;
        lightingPsoDesc.NumRenderTargets = 1;
        lightingPsoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
        lightingPsoDesc.SampleDesc.Count = 1;
        lightingPsoDesc.SampleMask = UINT_MAX;
        lightingPsoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    }
    ComPtr<ID3D12PipelineState> lightingPSO;
    hr = context.GetDevice()->CreateGraphicsPipelineState(&lightingPsoDesc, IID_PPV_ARGS(&lightingPSO));
    if (FAILED(hr)) std::cout << "failed creating lighting PSO!! Error code: " << std::hex << hr << '\n';
    #pragma region cb
    D3D12_RANGE readRange = {0, 0};

    ComPtr<ID3D12Resource> shadowCB;
    UINT8* pMappedShadowCB = nullptr;
    D3D12_HEAP_PROPERTIES cbHeapProps = {};
    cbHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC shadowCBDesc = {};
    shadowCBDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    shadowCBDesc.Width = CalculateConstantBufferSize(sizeof(ShadowFrameConstants));
    shadowCBDesc.Height = 1;
    shadowCBDesc.DepthOrArraySize = 1;
    shadowCBDesc.MipLevels = 1;
    shadowCBDesc.Format = DXGI_FORMAT_UNKNOWN;
    shadowCBDesc.SampleDesc.Count = 1;
    shadowCBDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    context.GetDevice()->CreateCommittedResource(
        &cbHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &shadowCBDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&shadowCB)
    );
    shadowCB->Map(0, &readRange, reinterpret_cast<void**>(&pMappedShadowCB));

    ComPtr<ID3D12Resource> objectCB;
    UINT8* pMappedObjectCB = nullptr;
    D3D12_RESOURCE_DESC objectCBDesc = {};
    objectCBDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    objectCBDesc.Width = CalculateConstantBufferSize(sizeof(ObjectConstants));
    objectCBDesc.Height = 1;
    objectCBDesc.DepthOrArraySize = 1;
    objectCBDesc.MipLevels = 1;
    objectCBDesc.Format = DXGI_FORMAT_UNKNOWN;
    objectCBDesc.SampleDesc.Count = 1;
    objectCBDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    context.GetDevice()->CreateCommittedResource(
        &cbHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &objectCBDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&objectCB)
    );
    objectCB->Map(0, &readRange, reinterpret_cast<void**>(&pMappedObjectCB));

    ComPtr<ID3D12Resource> frameCB;
    UINT8* pMappedFrameCB = nullptr;
    D3D12_RESOURCE_DESC frameCBDesc = {};
    frameCBDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    frameCBDesc.Width = CalculateConstantBufferSize(sizeof(FrameConstants));
    frameCBDesc.Height = 1;
    frameCBDesc.DepthOrArraySize = 1;
    frameCBDesc.MipLevels = 1;
    frameCBDesc.Format = DXGI_FORMAT_UNKNOWN;
    frameCBDesc.SampleDesc.Count = 1;
    frameCBDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    context.GetDevice()->CreateCommittedResource(
        &cbHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &frameCBDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&frameCB)
    );
    frameCB->Map(0, &readRange, reinterpret_cast<void**>(&pMappedFrameCB));

    ComPtr<ID3D12Resource> lightingCB;
    UINT8* pMappedLightingCB = nullptr;
    D3D12_RESOURCE_DESC lightingCBDesc = {};
    lightingCBDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    lightingCBDesc.Width = CalculateConstantBufferSize(sizeof(LightingConstants));
    lightingCBDesc.Height = 1;
    lightingCBDesc.DepthOrArraySize = 1;
    lightingCBDesc.MipLevels = 1;
    lightingCBDesc.Format = DXGI_FORMAT_UNKNOWN;
    lightingCBDesc.SampleDesc.Count = 1;
    lightingCBDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    context.GetDevice()->CreateCommittedResource(
        &cbHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &lightingCBDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&lightingCB)
    );
    lightingCB->Map(0, &readRange, reinterpret_cast<void**>(&pMappedLightingCB));
    #pragma endregion

    context.EndFrame();

    const D3D12_VIEWPORT cameraViewport = {
        0.0f, 0.0f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.0f, 1.0f
    };
    const D3D12_RECT cameraScissor = {
        0, 0, static_cast<LONG>(WIDTH), static_cast<LONG>(HEIGHT)
    };
    const float aspectRatio = static_cast<float>(WIDTH) / static_cast<float>(HEIGHT);

    ID3D12DescriptorHeap* srvHeaps[] = {context.GetGlobalSRVHeap()};

    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        context.BeginFrame();

        float time = static_cast<float>(glfwGetTime());
        uint32_t frame_idx = context.GetFrameIndex();
        ID3D12GraphicsCommandList* cmdList = context.GetCommandList();
        const XMVECTOR lightDirection = XMVector3Normalize(XMVectorSet(-1.0f, 3.0f, -2.0f, 0.0f));
        const XMVECTOR target = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
        const XMVECTOR lightEye = XMVectorAdd(target, XMVectorScale(lightDirection, 40.0f));
        XMFLOAT4 lightPosition = {};
        XMStoreFloat4(&lightPosition, lightEye);
        lightPosition.w = 1.0f;
        XMVECTOR lightUp = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        if (std::fabs(XMVectorGetX(XMVector3Dot(lightDirection, lightUp))) > 0.98f)
            lightUp = XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
        const XMMATRIX lightView = XMMatrixLookAtLH(lightEye, target, lightUp);
        const XMMATRIX lightProjection = XMMatrixOrthographicLH(80.0f, 80.0f, 0.1f, 80.0f);
        const XMMATRIX lightViewProj = lightView * lightProjection;
        const XMFLOAT4 viewPosition = {sin(time)*4, 2.2f, -5.0f, 1.0f};
        const XMMATRIX view = XMMatrixLookAtLH(XMLoadFloat4(&viewPosition), target, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
        const XMMATRIX proj = XMMatrixPerspectiveFovLH(XMConvertToRadians(45.0f), aspectRatio, 0.1f, 100.0f);
        const XMMATRIX model = XMMatrixIdentity();

        // ------------------------------------------------------------
        // 1. SHADOW PASS: render scene depth from the light's viewpoint.
        // ------------------------------------------------------------
        context.TransitionShadowMapToWrite();
        context.SetupShadowPass();
        context.ClearShadowMap();

        cmdList->SetGraphicsRootSignature(geometryRootSig.Get());
        cmdList->SetPipelineState(shadowPSO.Get());

        cmdList->SetGraphicsRootConstantBufferView(0, objectCB->GetGPUVirtualAddress());
        cmdList->SetGraphicsRootConstantBufferView(1, shadowCB->GetGPUVirtualAddress());

        ObjectConstants objectCBData = {};
        objectCBData.model = XMMatrixTranspose(model);
        objectCBData.albedoIndex = 0;
        objectCBData.normalIndex = 1;
        objectCBData.materialIndex = 2;
        memcpy(pMappedObjectCB, &objectCBData, sizeof(ObjectConstants));

        ShadowFrameConstants shadowFrameData = {};
        shadowFrameData.lightViewProj = XMMatrixTranspose(lightViewProj);
        memcpy(pMappedShadowCB, &shadowFrameData, sizeof(ShadowFrameConstants));

        cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        D3D12_VERTEX_BUFFER_VIEW vbView = vb.GetVBView();
        D3D12_INDEX_BUFFER_VIEW ibView = ib.GetIBView();
        cmdList->IASetVertexBuffers(0, 1, &vbView);
        cmdList->IASetIndexBuffer(&ibView);
        cmdList->DrawIndexedInstanced(36, 1, 0, 0, 0);
        D3D12_VERTEX_BUFFER_VIEW groundVBView = groundVB.GetVBView();
        D3D12_INDEX_BUFFER_VIEW groundIBView = groundIB.GetIBView();
        cmdList->IASetVertexBuffers(0, 1, &groundVBView);
        cmdList->IASetIndexBuffer(&groundIBView);
        cmdList->DrawIndexedInstanced(6, 1, 0, 0, 0);

        context.TransitionShadowMapToRead();

        // ------------------------------------------------------------
        // 2. GEOMETRY PASS: render camera-visible G-buffer data.
        // ------------------------------------------------------------
        cmdList->RSSetViewports(1, &cameraViewport);
        cmdList->RSSetScissorRects(1, &cameraScissor);

        context.ConfigMRT();             // Transitions G-buffers and binds camera DSV.
        context.ClearDepthStencilMap();  // Clear camera depth, not shadow depth.

        cmdList->SetGraphicsRootSignature(geometryRootSig.Get());
        cmdList->SetPipelineState(gbufferPSO.Get());

        FrameConstants frameData = {};
        frameData.viewProj = XMMatrixTranspose(view * proj);
        frameData.lightPosition = lightPosition;
        frameData.viewPosition = viewPosition;
        memcpy(pMappedFrameCB, &frameData, sizeof(FrameConstants));

        cmdList->SetGraphicsRootConstantBufferView(0, objectCB->GetGPUVirtualAddress());
        cmdList->SetGraphicsRootConstantBufferView(1, frameCB->GetGPUVirtualAddress());

        cmdList->SetDescriptorHeaps(_countof(srvHeaps), srvHeaps);
        cmdList->SetGraphicsRootDescriptorTable(2, context.GetGlobalSRVHeap()->GetGPUDescriptorHandleForHeapStart());

        cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        cmdList->IASetVertexBuffers(0, 1, &vbView);
        cmdList->IASetIndexBuffer(&ibView);
        cmdList->DrawIndexedInstanced(36, 1, 0, 0, 0);
        cmdList->IASetVertexBuffers(0, 1, &groundVBView);
        cmdList->IASetIndexBuffer(&groundIBView);
        cmdList->DrawIndexedInstanced(6, 1, 0, 0, 0);

        context.TransitionGBuffersToRead();

        // ------------------------------------------------------------
        // 3. SSAO PASS
        // ------------------------------------------------------------
        
        XMFLOAT4X4 viewT = {};
        XMFLOAT4X4 projT = {};

        XMStoreFloat4x4(&viewT, XMMatrixTranspose(view));
        XMStoreFloat4x4(&projT, XMMatrixTranspose(proj));
        ssao.Execute(frame_idx, viewT, projT);

        // ------------------------------------------------------------
        // 4. LIGHTING PASS: sample G-buffers and shadow map.
        // ------------------------------------------------------------

        D3D12_CPU_DESCRIPTOR_HANDLE lightingRTV = fxaa.GetSceneColorRTV();

        const float lightingClear[] = {0.0f, 0.0f, 0.0f, 0.0f};
        cmdList->ClearRenderTargetView(
            lightingRTV,
            lightingClear,
            0,
            nullptr
        );

        cmdList->OMSetRenderTargets(1, &lightingRTV, FALSE, nullptr);
        cmdList->SetPipelineState(lightingPSO.Get());
        cmdList->SetGraphicsRootSignature(lightingRootSig.Get());

        LightingConstants lightingCBData{};
        lightingCBData.lightPosition = lightPosition;
        lightingCBData.viewPosition = viewPosition;
        lightingCBData.lightColorIntensity = XMFLOAT4(1.0f, 1.0f, 1.0f, 7000.0f);
        lightingCBData.frameIndex = frame_idx;
        lightingCBData.ssaoIndex = ssao.GetOutputSRVIndex(frame_idx);
        XMStoreFloat4(&lightingCBData.lightDirection, lightDirection);
        lightingCBData.lightDirection.w = 0.0f;
        lightingCBData.lightViewProj = XMMatrixTranspose(lightViewProj);
        lightingCBData.shadowMapIndex = context.GetShadowMapSRVIndex();
        memcpy(pMappedLightingCB, &lightingCBData, sizeof(LightingConstants));

        cmdList->SetGraphicsRootConstantBufferView(0, lightingCB->GetGPUVirtualAddress());
        cmdList->SetDescriptorHeaps(_countof(srvHeaps), srvHeaps);
        cmdList->SetGraphicsRootDescriptorTable(1, context.GetGlobalSRVHeap()->GetGPUDescriptorHandleForHeapStart());

        cmdList->DrawInstanced(3, 1, 0, 0);

        // ------------------------------------------------------------
        // 5. FXAA PASS
        // ------------------------------------------------------------
        D3D12_RESOURCE_BARRIER backBufferBarrier =
            CD3DX12_RESOURCE_BARRIER::Transition(
                context.GetCurrentRenderTarget(),
                D3D12_RESOURCE_STATE_PRESENT,
                D3D12_RESOURCE_STATE_RENDER_TARGET
            );
        cmdList->ResourceBarrier(1, &backBufferBarrier);

        fxaa.Execute();

        // Backbuffer is ready for presentation.
        backBufferBarrier = CD3DX12_RESOURCE_BARRIER::Transition(
            context.GetCurrentRenderTarget(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PRESENT
        );

        cmdList->ResourceBarrier(1, &backBufferBarrier);

        fxaa.Execute();

        backBufferBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        backBufferBarrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        cmdList->ResourceBarrier(1, &backBufferBarrier);

        context.EndFrame();
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}