#include "pch.h"
#include "D3D12SSAO.h"

#include <random>
#include <cmath>

void D3D12SSAO::Init(
    UINT ssaoSrvBaseIndex,
    DXGI_FORMAT outputFormat,
    UINT width,
    UINT height,
    ID3DBlob* vertexShader,
    ID3DBlob* pixelShader)
{
    ID3D12Device* device = context.GetDevice();
    ID3D12DescriptorHeap* globalSrvHeap = context.GetGlobalSRVHeap();

    // Global descriptor table starts at heap index 0.
    m_srvTableBase = globalSrvHeap->GetGPUDescriptorHandleForHeapStart();

    // Reserve one SRV per frame.
    for (UINT i = 0; i < FRAME_COUNT; ++i)
        m_ssaoSrvIndices[i] = ssaoSrvBaseIndex + i;

    GenerateKernel();
    CreateOutputResources(width, height);
    CreateRootSignature();
    CreatePipelineState(vertexShader, pixelShader, outputFormat);
    CreateConstantBuffers();
}

void D3D12SSAO::Execute(
    UINT frameIndex,
    const XMFLOAT4X4& viewTransposed,
    const XMFLOAT4X4& projectionTransposed)
{
    ID3D12GraphicsCommandList* cmd = context.GetCommandList();

    assert(frameIndex < FRAME_COUNT);

    UpdateConstants(
        frameIndex,
        viewTransposed,
        projectionTransposed
    );

    ID3D12Resource* output = m_ssaoTextures[frameIndex].Get();

    auto toRT = CD3DX12_RESOURCE_BARRIER::Transition(
        output,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    cmd->ResourceBarrier(1, &toRT);


    D3D12_VIEWPORT viewport = {};
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = float(m_width);
    viewport.Height = float(m_height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;

    D3D12_RECT scissor = {
        0, 0,
        LONG(m_width),
        LONG(m_height)
    };

    cmd->RSSetViewports(1, &viewport);
    cmd->RSSetScissorRects(1, &scissor);

    cmd->OMSetRenderTargets(
        1,
        &m_ssaoRTVs[frameIndex],
        FALSE,
        nullptr
    );

    const float clearColor[] = {1, 1, 1, 1};

    cmd->ClearRenderTargetView(
        m_ssaoRTVs[frameIndex],
        clearColor,
        0,
        nullptr
    );

    ID3D12DescriptorHeap* heaps[] = {context.GetGlobalSRVHeap()};
    cmd->SetDescriptorHeaps(1, heaps);

    cmd->SetPipelineState(m_pipelineState.Get());
    cmd->SetGraphicsRootSignature(m_rootSignature.Get());

    cmd->SetGraphicsRootConstantBufferView(0, m_constantBuffers[frameIndex]->GetGPUVirtualAddress());
    cmd->SetGraphicsRootDescriptorTable(1, m_srvTableBase);

    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    cmd->DrawInstanced(3, 1, 0, 0);

    auto toSRV = CD3DX12_RESOURCE_BARRIER::Transition(
        output,
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );
    cmd->ResourceBarrier(1, &toSRV);
}

void D3D12SSAO::Resize(
    UINT width,
    UINT height)
{
    ID3D12Device* device = context.GetDevice();

    for (UINT i = 0; i < FRAME_COUNT; ++i)
        m_ssaoTextures[i].Reset();

    m_rtvHeap.Reset();
    CreateOutputResources(width, height);
}

void D3D12SSAO::CreateConstantBuffers()
{
    ID3D12Device* device = context.GetDevice();
    const UINT64 bufferSize = (sizeof(SSAOConstants) + 255u) & ~255u;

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
        if (FAILED(hr))
            throw std::runtime_error("Failed creating SSAO constant buffer");


        hr = m_constantBuffers[i]->Map(
            0,
            &readRange,
            &m_constantBufferMapped[i]
        );
        if (FAILED(hr))
            throw std::runtime_error("Failed mapping SSAO constant buffer");
    }
}
void D3D12SSAO::UpdateConstants(
    UINT frameIndex,
    const XMFLOAT4X4& viewTransposed,
    const XMFLOAT4X4& projectionTransposed)
{
    SSAOConstants constants = {};
    constants.view = viewTransposed;
    constants.projection = projectionTransposed;
    constants.frameIndex = frameIndex;
    constants.sampleCount = MAX_SAMPLES;
    constants.radius = 0.5f;
    constants.bias = 0.025f;
    constants.power = 1.5f;
    constants.intensity = 1.0f;

    memcpy(
        constants.samples,
        m_kernel,
        sizeof(m_kernel)
    );

    memcpy(
        m_constantBufferMapped[frameIndex],
        &constants,
        sizeof(constants)
    );
}

void D3D12SSAO::CreateOutputResources(UINT width, UINT height)
{
    m_width = width;
    m_height = height;
    ID3D12Device* device = context.GetDevice();

    // Create a CPU-only RTV heap.
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heapDesc.NumDescriptors = D3D12Context::FRAME_COUNT;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

    HRESULT hr = device->CreateDescriptorHeap(
        &heapDesc,
        IID_PPV_ARGS(&m_rtvHeap)
    );
    if (FAILED(hr))
        throw std::runtime_error("Failed creating SSAO RTV heap");

    auto rtvHandle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DXGI_FORMAT_R8_UNORM;
    clearValue.Color[0] = 1.0f;

    D3D12_RESOURCE_DESC resourceDesc = {};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Width = width;
    resourceDesc.Height = height;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.Format = DXGI_FORMAT_R8_UNORM;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_HEAP_PROPERTIES heapProperties = {};
    heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

    for (UINT i = 0; i < FRAME_COUNT; ++i)
    {
        // Create the underlying texture.
        hr = device->CreateCommittedResource(
            &heapProperties,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            &clearValue,
            IID_PPV_ARGS(&m_ssaoTextures[i])
        );
        if (FAILED(hr))
            throw std::runtime_error("Failed creating SSAO texture");

        // Create its RTV.
        m_ssaoRTVs[i] = rtvHandle;
        device->CreateRenderTargetView(
            m_ssaoTextures[i].Get(),
            nullptr,
            m_ssaoRTVs[i]
        );

        rtvHandle.ptr += context.GetRTVDescriptorSize();

        // Create its SRV in the existing global shader-visible heap.
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandle = context.GetGlobalSRVHeap()->GetCPUDescriptorHandleForHeapStart();
        srvHandle.ptr += SIZE_T(m_ssaoSrvIndices[i]) * context.GetSRVDescriptorSize();

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = DXGI_FORMAT_R8_UNORM;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Texture2D.MipLevels = 1;

        device->CreateShaderResourceView(
            m_ssaoTextures[i].Get(),
            &srvDesc,
            srvHandle
        );
    }
}

void D3D12SSAO::CreateRootSignature()
{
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

    D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc = {};
    rootSignatureDesc.NumParameters = 2;
    rootSignatureDesc.pParameters = rootParams;
    rootSignatureDesc.NumStaticSamplers = 0;
    rootSignatureDesc.pStaticSamplers = nullptr;
    rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> signatureBlob;
    ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3D12SerializeRootSignature(
        &rootSignatureDesc,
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
void D3D12SSAO::CreatePipelineState(
    ID3DBlob* vertexShader,
    ID3DBlob* pixelShader,
    DXGI_FORMAT outputFormat)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso = {};
    pso.pRootSignature = m_rootSignature.Get();
    pso.VS = {vertexShader->GetBufferPointer(), vertexShader->GetBufferSize()};
    pso.PS = {pixelShader->GetBufferPointer(), pixelShader->GetBufferSize()};
    pso.InputLayout = {nullptr, 0};
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = outputFormat;
    pso.DSVFormat = DXGI_FORMAT_UNKNOWN;

    pso.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    pso.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    pso.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    pso.DepthStencilState.DepthEnable = FALSE;
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    pso.DepthStencilState.StencilEnable = FALSE;

    pso.SampleDesc.Count = 1;
    pso.SampleDesc.Quality = 0;
    pso.SampleMask = UINT_MAX;

    HRESULT hr = context.GetDevice()->CreateGraphicsPipelineState(
        &pso,
        IID_PPV_ARGS(&m_pipelineState)
    );

    if (FAILED(hr))
        throw std::runtime_error("SSAO PSO creation failed");
}

void D3D12SSAO::GenerateKernel()
{
    std::mt19937 rng(12345); // Fixed seed for reproducible results.

    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::uniform_real_distribution<float> signedUnit(-1.0f, 1.0f);

    for (UINT i = 0; i < MAX_SAMPLES; ++i)
    {
        float x, y, z;
        float lengthSquared;

        // Rejection sampling inside the unit hemisphere.
        do
        {
            x = signedUnit(rng);
            y = signedUnit(rng);
            z = unit(rng);

            lengthSquared = x * x + y * y + z * z;
        } while (lengthSquared > 1.0f || lengthSquared < 0.000001f);

        // Normalize direction.
        float invLength = 1.0f / std::sqrt(lengthSquared);

        x *= invLength;
        y *= invLength;
        z *= invLength;

        // More samples near the surface origin.
        float t = float(i + 1) / float(MAX_SAMPLES);

        float scale = 0.1f + 0.9f * t * t;

        // Random distance, with center-biased distribution.
        float randomDistance = unit(rng) * scale;

        m_kernel[i] = XMFLOAT4(
            x * randomDistance,
            y * randomDistance,
            z * randomDistance,
            0.0f
        );
    }
}