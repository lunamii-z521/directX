#include "pch.h"
#include "D3D12Context.h"

D3D12Context::D3D12Context(HWND hwnd, uint32_t width, uint32_t height) { Init(hwnd, width, height); }
D3D12Context::~D3D12Context() { Shutdown(); }

bool D3D12Context::Init(HWND hwnd, uint32_t width, uint32_t height)
{
    // creating device & factory
    D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device));
    CreateDXGIFactory2(0, IID_PPV_ARGS(&m_factory));

    // creating cmd queue
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueue));

    // creating swap chain
    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
    swapChainDesc.BufferCount = FRAME_COUNT;
    swapChainDesc.Width = width;
    swapChainDesc.Height = height;
    swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.SampleDesc.Count = 1;
    ComPtr<IDXGISwapChain1> swapChain1;
    m_factory->CreateSwapChainForHwnd(
        m_commandQueue.Get(),
        hwnd,
        &swapChainDesc,
        nullptr,
        nullptr,
        &swapChain1
    );
    swapChain1.As(&m_swapChain);
    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

    // creating rtvs
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};
    rtvHeapDesc.NumDescriptors = FRAME_COUNT + (GBUFFER_ELEMENT_COUNT * FRAME_COUNT);
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap));

    m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart());
    for (UINT i = 0; i < FRAME_COUNT; i++)
    {
        m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_renderTargets[i]));
        m_device->CreateRenderTargetView(m_renderTargets[i].Get(), nullptr, rtvHandle);
        rtvHandle.ptr += m_rtvDescriptorSize; // Offset handle pointer manually
    }

    // creating cmd
    for (UINT i = 0; i < FRAME_COUNT; i++)
        m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocators[i]));
    m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_commandAllocators[0].Get(), nullptr, IID_PPV_ARGS(&m_commandList));
    m_commandList->Close();
    m_commandAllocators[0]->Reset();
    m_commandList->Reset(m_commandAllocators[0].Get(), nullptr);

    // creating fence
    m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence));
    m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
    heapDesc.NumDescriptors = 10000;
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    m_device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_srvHeap));

    m_commandList->Close();
    ID3D12CommandList* ppCommandLists[] = {m_commandList.Get()};
    m_commandQueue->ExecuteCommandLists(1, ppCommandLists);

    return true;
}
void D3D12Context::Shutdown()
{
    CloseHandle(m_fenceEvent);
}

void D3D12Context::BeginFrame()
{
    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

    if (m_fence->GetCompletedValue() < m_frameFenceValues[m_frameIndex])
    {
        m_fence->SetEventOnCompletion(m_frameFenceValues[m_frameIndex], m_fenceEvent);
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }

    m_commandAllocators[m_frameIndex]->Reset();
    m_commandList->Reset(m_commandAllocators[m_frameIndex].Get(), nullptr);
}
void D3D12Context::EndFrame()
{
    m_commandList->Close();

    ID3D12CommandList* ppCommandLists[] = {m_commandList.Get()};
    m_commandQueue->ExecuteCommandLists(_countof(ppCommandLists), ppCommandLists);

    m_swapChain->Present(1, 0);

    m_fenceValue++;
    m_commandQueue->Signal(m_fence.Get(), m_fenceValue);
    m_frameFenceValues[m_frameIndex] = m_fenceValue;
}

void D3D12Context::ClearRTV()
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = GetCurrentRTVHandle();
    m_commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
}

void D3D12Context::CreateSRV(ID3D12Resource* pTexture)
{
    UINT descriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    CD3DX12_CPU_DESCRIPTOR_HANDLE cpuHandle(m_srvHeap->GetCPUDescriptorHandleForHeapStart(), AllocateTextureIndex(), descriptorSize);

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    m_device->CreateShaderResourceView(pTexture, &srvDesc, cpuHandle);
}

void D3D12Context::CreateDSV(uint32_t width, uint32_t height)
{
    m_dsvDescriptorSize =
        m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

    D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc = {};
    dsvHeapDesc.NumDescriptors = 2;
    dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

    HRESULT hr = m_device->CreateDescriptorHeap(
        &dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap)
    );
    if (FAILED(hr))
    {
        OutputDebugStringA("Failed to create DSV heap.\n");
        return;
    }

    CreateDepthStencilMap(width, height);
    if (!m_depthStencilMap)
        return;

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvViewDesc = {};
    dsvViewDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsvViewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvViewDesc.Flags = D3D12_DSV_FLAG_NONE;
    dsvViewDesc.Texture2D.MipSlice = 0;

    m_device->CreateDepthStencilView(
        m_depthStencilMap.Get(),
        &dsvViewDesc,
        m_dsvHeap->GetCPUDescriptorHandleForHeapStart()
    );
}
void D3D12Context::ClearDepthStencilMap()
{
    m_commandList->ClearDepthStencilView(
        m_dsvHeap->GetCPUDescriptorHandleForHeapStart(),
        D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr
    );
}
void D3D12Context::ClearShadowMap()
{
    m_commandList->ClearDepthStencilView(
        GetShadowDSV(),
        D3D12_CLEAR_FLAG_DEPTH,
        1.0f,
        0,
        0,
        nullptr
    );
}

void D3D12Context::CreateDepthStencilMap(uint32_t width, uint32_t height)
{
    D3D12_RESOURCE_DESC depthDesc = {};
    depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depthDesc.Alignment = 0;
    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.DepthOrArraySize = 1;
    depthDesc.MipLevels = 1;
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_HEAP_PROPERTIES depthHeapProps = {};
    depthHeapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_CLEAR_VALUE depthOptimizedClearValue = {};
    depthOptimizedClearValue.Format = DXGI_FORMAT_D32_FLOAT;
    depthOptimizedClearValue.DepthStencil.Depth = 1.0f;
    depthOptimizedClearValue.DepthStencil.Stencil = 0;

    const HRESULT hr = m_device->CreateCommittedResource(
        &depthHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &depthDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        &depthOptimizedClearValue,
        IID_PPV_ARGS(&m_depthStencilMap)
    );

    if (FAILED(hr))
        OutputDebugStringA("Failed to create camera depth-stencil resource.\n");
}

void D3D12Context::CreateShadowMap(uint32_t width, uint32_t height)
{
    if (!m_dsvHeap || !m_srvHeap)
    {
        OutputDebugStringA("CreateDSV must run before CreateShadowMap.\n");
        return;
    }

    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_HEAP_PROPERTIES heapProps = {};
    heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DXGI_FORMAT_D32_FLOAT;
    clearValue.DepthStencil.Depth = 1.0f;
    clearValue.DepthStencil.Stencil = 0;

    HRESULT hr = m_device->CreateCommittedResource(
        &heapProps,
        D3D12_HEAP_FLAG_NONE,
        &desc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        &clearValue,
        IID_PPV_ARGS(&m_shadowMap)
    );

    if (FAILED(hr))
    {
        OutputDebugStringA("Failed to create shadow map.\n");
        return;
    }

    m_shadowViewport = {
        0.0f, 0.0f,
        static_cast<float>(width), static_cast<float>(height),
        0.0f, 1.0f
    };
    m_shadowScissor = {
        0, 0, static_cast<LONG>(width), static_cast<LONG>(height)
    };

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
    dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
    dsvDesc.Texture2D.MipSlice = 0;

    m_device->CreateDepthStencilView(
        m_shadowMap.Get(),
        &dsvDesc,
        GetShadowDSV()
    );

    // Append the SRV once. The index returned to Lighting.hlsl must be the
    // exact descriptor slot into which this SRV is written.
    const UINT srvDescriptorSize =
        m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    m_shadowMapSRVIndex = AllocateTextureIndex();
    CD3DX12_CPU_DESCRIPTOR_HANDLE srvHandle(
        m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
        m_shadowMapSRVIndex,
        srvDescriptorSize
    );

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    m_device->CreateShaderResourceView(
        m_shadowMap.Get(),
        &srvDesc,
        srvHandle
    );

    m_srvDescriptorSize = srvDescriptorSize;
}
void D3D12Context::SetupShadowPass()
{
    const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = GetShadowDSV();

    // A depth-only pass has zero color render targets.
    m_commandList->OMSetRenderTargets(0, nullptr, FALSE, &dsvHandle);

    // Match the dimensions of the shadow-map texture, not the window.
    m_commandList->RSSetViewports(1, &m_shadowViewport);
    m_commandList->RSSetScissorRects(1, &m_shadowScissor);
}
D3D12_CPU_DESCRIPTOR_HANDLE D3D12Context::GetShadowDSV() const
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle =
        m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += m_dsvDescriptorSize;

    return handle;
}

void D3D12Context::TransitionShadowMapToRead()
{
    auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        m_shadowMap.Get(),
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );

    m_commandList->ResourceBarrier(1, &barrier);
}
void D3D12Context::TransitionShadowMapToWrite()
{
    auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(
        m_shadowMap.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_DEPTH_WRITE
    );

    m_commandList->ResourceBarrier(1, &barrier);
}

D3D12_CPU_DESCRIPTOR_HANDLE D3D12Context::GetCurrentRTVHandle() const
{
    D3D12_CPU_DESCRIPTOR_HANDLE res(m_rtvHeap->GetCPUDescriptorHandleForHeapStart());
    res.ptr += m_frameIndex * m_rtvDescriptorSize;
    return res;
}

void D3D12Context::CreateGBuffers(uint32_t width, uint32_t height)
{
    D3D12_HEAP_PROPERTIES heapProps = {};
    heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    // Helper lambda to create a render target texture
    auto CreateRTResource = [&](DXGI_FORMAT format, ComPtr<ID3D12Resource>& outResource)
    {
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        D3D12_CLEAR_VALUE clearValue = {};
        clearValue.Format = format;
        clearValue.Color[0] = clearColor[0]; clearValue.Color[1] = clearColor[1];
        clearValue.Color[2] = clearColor[2]; clearValue.Color[3] = clearColor[3];

        m_device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            &clearValue,
            IID_PPV_ARGS(&outResource)
        );
    };

    for (UINT i = 0; i < FRAME_COUNT; i++)
    {
        CreateRTResource(DXGI_FORMAT_R8G8B8A8_UNORM, m_gBuffers[i].albedo);
        CreateRTResource(DXGI_FORMAT_R16G16B16A16_FLOAT, m_gBuffers[i].normal);
        CreateRTResource(DXGI_FORMAT_R8G8B8A8_UNORM, m_gBuffers[i].materialORM);
        CreateRTResource(DXGI_FORMAT_R16G16B16A16_FLOAT, m_gBuffers[i].worldPos);

        uint32_t baseIndex = FRAME_COUNT + (i * GBUFFER_ELEMENT_COUNT);
        CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(
            m_rtvHeap->GetCPUDescriptorHandleForHeapStart(),
            baseIndex,
            m_rtvDescriptorSize
        );

        m_device->CreateRenderTargetView(m_gBuffers[i].albedo.Get(), nullptr, rtvHandle);
        rtvHandle.ptr += m_rtvDescriptorSize;
        m_device->CreateRenderTargetView(m_gBuffers[i].normal.Get(), nullptr, rtvHandle);
        rtvHandle.ptr += m_rtvDescriptorSize;
        m_device->CreateRenderTargetView(m_gBuffers[i].materialORM.Get(), nullptr, rtvHandle);
        rtvHandle.ptr += m_rtvDescriptorSize;
        m_device->CreateRenderTargetView(m_gBuffers[i].worldPos.Get(), nullptr, rtvHandle);
    }
}
void D3D12Context::CreateGBufferSRVs()
{
    UINT descriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    for (UINT i = 0; i < FRAME_COUNT; i++)
    {
        // 1. Albedo SRV
        CD3DX12_CPU_DESCRIPTOR_HANDLE albedoCpuHandle(
            m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
            AllocateTextureIndex(),
            descriptorSize
        );
        D3D12_SHADER_RESOURCE_VIEW_DESC albedoDesc = {};
        albedoDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        albedoDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        albedoDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        albedoDesc.Texture2D.MipLevels = 1;
        m_device->CreateShaderResourceView(m_gBuffers[i].albedo.Get(), &albedoDesc, albedoCpuHandle);

        // 2. Normal SRV
        CD3DX12_CPU_DESCRIPTOR_HANDLE normalCpuHandle(
            m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
            AllocateTextureIndex(),
            descriptorSize
        );
        D3D12_SHADER_RESOURCE_VIEW_DESC normalDesc = albedoDesc;
        normalDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        m_device->CreateShaderResourceView(m_gBuffers[i].normal.Get(), &normalDesc, normalCpuHandle);

        // 3. Material SRV
        CD3DX12_CPU_DESCRIPTOR_HANDLE materialORMCpuHandle(
            m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
            AllocateTextureIndex(),
            descriptorSize
        );
        D3D12_SHADER_RESOURCE_VIEW_DESC materialORMDesc = albedoDesc;
        materialORMDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        m_device->CreateShaderResourceView(m_gBuffers[i].materialORM.Get(), &materialORMDesc, materialORMCpuHandle);

        // 4. WorldPos SRV
        CD3DX12_CPU_DESCRIPTOR_HANDLE worldPosCpuHandle(
            m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
            AllocateTextureIndex(),
            descriptorSize
        );
        D3D12_SHADER_RESOURCE_VIEW_DESC worldPosDesc = albedoDesc;
        worldPosDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        m_device->CreateShaderResourceView(m_gBuffers[i].worldPos.Get(), &worldPosDesc, worldPosCpuHandle);
    }
}

void D3D12Context::TransitionGBuffersToRead()
{
    D3D12_RESOURCE_BARRIER barriers[GBUFFER_ELEMENT_COUNT] = {};
    barriers[0] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].albedo.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );
    barriers[1] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].normal.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );
    barriers[2] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].materialORM.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );
    barriers[3] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].worldPos.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );

    m_commandList->ResourceBarrier(GBUFFER_ELEMENT_COUNT, barriers);
}
void D3D12Context::ConfigMRT()
{
    D3D12_RESOURCE_BARRIER barriers[GBUFFER_ELEMENT_COUNT] = {};
    barriers[0] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].albedo.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    barriers[1] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].normal.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    barriers[2] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].materialORM.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    barriers[3] = CD3DX12_RESOURCE_BARRIER::Transition(
        m_gBuffers[m_frameIndex].worldPos.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    m_commandList->ResourceBarrier(GBUFFER_ELEMENT_COUNT, barriers);

    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = GetCurrentRTVHandle();
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    uint32_t baseIndex = FRAME_COUNT + m_frameIndex * GBUFFER_ELEMENT_COUNT;

    CD3DX12_CPU_DESCRIPTOR_HANDLE albedoHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(), baseIndex + 0, m_rtvDescriptorSize);
    CD3DX12_CPU_DESCRIPTOR_HANDLE normalHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(), baseIndex + 1, m_rtvDescriptorSize);
    CD3DX12_CPU_DESCRIPTOR_HANDLE materialORMHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(), baseIndex + 2, m_rtvDescriptorSize);
    CD3DX12_CPU_DESCRIPTOR_HANDLE worldPosHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart(), baseIndex + 3, m_rtvDescriptorSize);

    CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandles[GBUFFER_ELEMENT_COUNT] = {albedoHandle, normalHandle, materialORMHandle, worldPosHandle};

    m_commandList->OMSetRenderTargets(GBUFFER_ELEMENT_COUNT, rtvHandles, FALSE, &dsvHandle);

    m_commandList->ClearRenderTargetView(albedoHandle, clearColor, 0, nullptr);
    m_commandList->ClearRenderTargetView(normalHandle, clearColor, 0, nullptr);
    m_commandList->ClearRenderTargetView(materialORMHandle, clearColor, 0, nullptr);

    const float emptyPosition[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    m_commandList->ClearRenderTargetView(worldPosHandle, emptyPosition, 0, nullptr);
}