#include "pch.h"
#include "D3D12FXAA.h"

void D3D12FXAA::Init(
    UINT fxaaSrvBaseIndex,
    UINT width, UINT height,
    ID3DBlob* vertexShader, ID3DBlob* pixelShader)
{
    ID3D12Device* device = context.GetDevice();
    ID3D12DescriptorHeap* globalSrvHeap = context.GetGlobalSRVHeap();

    m_srvTableBase = globalSrvHeap->GetGPUDescriptorHandleForHeapStart();

    for (UINT i = 0; i < FRAME_COUNT; ++i) m_sceneColorSrvIndices[i] = fxaaSrvBaseIndex + i;

    CreateOutputResource(width, height);
    CreateRootSig();
    CreatePSO(vertexShader, pixelShader);
    CreateConstantBuffers();
}

void D3D12FXAA::Execute()
{
    auto cmdList = context.GetCommandList();
    UINT frameIndex = context.GetFrameIndex();

    UpdateConstantBuffers();

    // Lighting's scene-color texture is now the FXAA input.
    ID3D12Resource* inputColor = m_sceneColorTextures[frameIndex].Get();

    cmdList->SetPipelineState(m_pipelineState.Get());
    cmdList->SetGraphicsRootSignature(m_rootSignature.Get());

    // FXAA writes directly to the swap-chain backbuffer.
    D3D12_CPU_DESCRIPTOR_HANDLE backBufferRTV = context.GetCurrentRTVHandle();
    cmdList->OMSetRenderTargets(1, &backBufferRTV, FALSE, nullptr);

    // Explicitly establish the FXAA viewport and scissor.
    D3D12_VIEWPORT viewport = {
        0.0f, 0.0f,
        static_cast<float>(m_width),
        static_cast<float>(m_height),
        0.0f, 1.0f
    };
    D3D12_RECT scissor = {
        0, 0,
        static_cast<LONG>(m_width),
        static_cast<LONG>(m_height)
    };
    cmdList->RSSetViewports(1, &viewport);
    cmdList->RSSetScissorRects(1, &scissor);

    ID3D12DescriptorHeap* srvHeaps[] = {context.GetGlobalSRVHeap()};
    cmdList->SetDescriptorHeaps(1, srvHeaps);

    cmdList->SetGraphicsRootConstantBufferView(
        0,
        m_constantBuffers[frameIndex]->GetGPUVirtualAddress()
    );
    cmdList->SetGraphicsRootDescriptorTable(
        1, m_srvTableBase
    );

    cmdList->IASetPrimitiveTopology(
        D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST
    );

    cmdList->DrawInstanced(3, 1, 0, 0);
}

void D3D12FXAA::CreateOutputResource(UINT width, UINT height)
{
    m_width = width;
    m_height = height;
    ID3D12Device* device = context.GetDevice();
    HRESULT hr = {};

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap_desc.NumDescriptors = FRAME_COUNT;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

    hr = device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&m_rtvHeap));
    if (FAILED(hr)) throw std::runtime_error("failed creating rtv descriptor heap in FXAA!!");

    D3D12_RESOURCE_DESC resourceDesc = {};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Width = width;
    resourceDesc.Height = height;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_HEAP_PROPERTIES heapProperties = {};
    heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    clearValue.Color[0] = 1.0f;

    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();

    for (UINT i = 0; i < FRAME_COUNT; ++i)
    {
        hr = device->CreateCommittedResource(
            &heapProperties,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            &clearValue,
            IID_PPV_ARGS(&m_sceneColorTextures[i])
        );

        m_sceneColorRTVs[i] = rtvHandle;
        device->CreateRenderTargetView(m_sceneColorTextures[i].Get(), nullptr, rtvHandle);
        rtvHandle.ptr += context.GetRTVDescriptorSize();

        D3D12_CPU_DESCRIPTOR_HANDLE srvHandle = context.GetGlobalSRVHeap()->GetCPUDescriptorHandleForHeapStart();
        srvHandle.ptr += SIZE_T(m_sceneColorSrvIndices[i]) * context.GetSRVDescriptorSize();
        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Texture2D.MipLevels = 1;

        device->CreateShaderResourceView(m_sceneColorTextures[i].Get(), &srvDesc, srvHandle);
    }
}

void D3D12FXAA::CreateRootSig()
{
    ID3D12Device* device = context.GetDevice();
    HRESULT hr = {};

    D3D12_DESCRIPTOR_RANGE srvRange = {};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = UINT_MAX;
    srvRange.BaseShaderRegister = 0;
    srvRange.RegisterSpace = 0;
    srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParams[2] = {};
    rootParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[0].Descriptor.ShaderRegister = 0;
    rootParams[0].Descriptor.RegisterSpace = 0;
    rootParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    rootParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[1].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[1].DescriptorTable.pDescriptorRanges = &srvRange;
    rootParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC linearClamp = {};
    linearClamp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    linearClamp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    linearClamp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    linearClamp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    linearClamp.MipLODBias = 0.0f;
    linearClamp.MaxAnisotropy = 1;
    linearClamp.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    linearClamp.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
    linearClamp.MinLOD = 0.0f;
    linearClamp.MaxLOD = D3D12_FLOAT32_MAX;
    linearClamp.ShaderRegister = 0;
    linearClamp.RegisterSpace = 0;
    linearClamp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC desc = {};
    desc.NumParameters = 2;
    desc.pParameters = rootParams;
    desc.NumStaticSamplers = 1;
    desc.pStaticSamplers = &linearClamp;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> signatureBlob;
    ComPtr<ID3DBlob> errorBlob;

    hr = D3D12SerializeRootSignature(
        &desc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        &signatureBlob,
        &errorBlob
    );
    if (FAILED(hr))
    {
        if (errorBlob)
        {
            std::cout
                << "SSAO Root Signature Serialization Error:\n"
                << static_cast<const char*>(
                    errorBlob->GetBufferPointer()
                    )
                << '\n';
        }

        throw std::runtime_error(
            "SSAO root signature serialization failed"
        );
    }

    hr = context.GetDevice()->CreateRootSignature(
        0,
        signatureBlob->GetBufferPointer(),
        signatureBlob->GetBufferSize(),
        IID_PPV_ARGS(&m_rootSignature)
    );

    if (FAILED(hr))
    {
        std::cout
            << "SSAO Root Signature Creation Failed: 0x"
            << std::hex << hr << '\n';

        throw std::runtime_error(
            "SSAO root signature creation failed"
        );
    }
}

void D3D12FXAA::CreatePSO(ID3DBlob* vertexShader, ID3DBlob* pixelShader)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = m_rootSignature.Get();
    desc.VS = {vertexShader->GetBufferPointer(), vertexShader->GetBufferSize()};
    desc.PS = {pixelShader->GetBufferPointer(), pixelShader->GetBufferSize()};
    desc.InputLayout = {nullptr, 0};
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.DSVFormat = DXGI_FORMAT_UNKNOWN;

    desc.BlendState =           CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    desc.RasterizerState =      CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    desc.DepthStencilState =    CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    desc.DepthStencilState.DepthEnable = FALSE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    desc.DepthStencilState.StencilEnable = FALSE;

    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.SampleMask = UINT_MAX;

    HRESULT hr = context.GetDevice()->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(&m_pipelineState)
    );
    if (FAILED(hr)) throw std::runtime_error("Failed creating FXAA PSO!");
}

void D3D12FXAA::CreateConstantBuffers()
{
    ID3D12Device* device = context.GetDevice();
    const UINT64 bufferSize = (sizeof(FXAAConstants) + 255u) & ~255u;

    D3D12_HEAP_PROPERTIES heapProperties = {};
    heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

    D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Buffer(bufferSize);

    static constexpr D3D12_RANGE readRange = {0, 0};
    for (UINT i = 0; i < FRAME_COUNT; ++i)
    {
        HRESULT hr = device->CreateCommittedResource(
            &heapProperties,
            D3D12_HEAP_FLAG_NONE,
            &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&m_constantBuffers[i])
        );
        if (FAILED(hr)) throw std::runtime_error("Failed creating FXAA constant buffer");

        hr = m_constantBuffers[i]->Map(
            0,
            &readRange,
            &m_constantBufferMapped[i]
        );
        if (FAILED(hr)) throw std::runtime_error("Failed mapping FXAA constant buffer");
    }
}

void D3D12FXAA::UpdateConstantBuffers()
{
    FXAAConstants constants = {};
    UINT frameIndex = context.GetFrameIndex();
    constants.sceneColorIndex = m_sceneColorSrvIndices[frameIndex];

    constants.inverseScreenSize = {
        1.0f / static_cast<float>(m_width),
        1.0f / static_cast<float>(m_height)
    };

    memcpy(
        m_constantBufferMapped[frameIndex],
        &constants,
        sizeof(FXAAConstants)
    );
}