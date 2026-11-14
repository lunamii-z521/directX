#pragma once

constexpr uint32_t FRAME_COUNT = 3;
constexpr float clearColor[] = {0.0f, 0.0f, 0.0f, 0.0f};

struct GBuffer
{
    ComPtr<ID3D12Resource> albedoTexture;
    ComPtr<ID3D12Resource> normalTexture;
    ComPtr<ID3D12Resource> materialTexture;
};

class D3D12Context
{
public:
    D3D12Context() = default;
    D3D12Context(HWND hwnd, uint32_t width, uint32_t height);
    virtual ~D3D12Context();

    bool Init(HWND hwnd, uint32_t width, uint32_t height);
    void Shutdown();
    void BeginFrame();
    void EndFrame();

    void CreateSRV(ID3D12Resource* pTexture);
    void CreateDSV(uint32_t width, uint32_t height);

    void ClearRTV();
    void ClearDSV();

    ID3D12Device* GetDevice() const { return m_device.Get(); }
    ID3D12GraphicsCommandList* GetCommandList() const { return m_commandList.Get(); }
    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentRTVHandle() const;
    ID3D12Resource* GetCurrentRenderTarget() const { return m_renderTargets[m_frameIndex].Get(); }
    ID3D12DescriptorHeap* GetGlobalSRVHeap() const { return m_srvHeap.Get(); }
    UINT GetFrameIndex() const { return m_frameIndex; }

    void CreateGBuffers(uint32_t width, uint32_t height);
    void CreateGBufferSRVs();
    void TransitionGBuffersToRead();
    void ConfigMRT();

private:
    ComPtr<ID3D12Device>                m_device;
    ComPtr<IDXGIFactory4>               m_factory;

    ComPtr<ID3D12GraphicsCommandList>   m_commandList;
    ComPtr<ID3D12CommandQueue>          m_commandQueue;
    ComPtr<ID3D12CommandAllocator>      m_commandAllocators[FRAME_COUNT];

    ComPtr<IDXGISwapChain3>             m_swapChain;
    UINT                                m_frameIndex = 0;

    GBuffer                             m_gBuffers[FRAME_COUNT];
    UINT                                m_rtvDescriptorSize = 0;

    ComPtr<ID3D12DescriptorHeap>        m_rtvHeap;
    ComPtr<ID3D12Resource>              m_renderTargets[FRAME_COUNT];
    ComPtr<ID3D12DescriptorHeap>        m_dsvHeap;
    ComPtr<ID3D12Resource>              m_depthStencilBuffer;

    ComPtr<ID3D12Fence>                 m_fence;
    UINT64                              m_fenceValue = 0;
    UINT64                              m_frameFenceValues[FRAME_COUNT] = {};
    HANDLE                              m_fenceEvent = nullptr;

    HWND m_hwnd = nullptr;
    uint32_t m_width = 1280;
    uint32_t m_height = 720;

    ComPtr<ID3D12DescriptorHeap> m_srvHeap;
    UINT m_texIndex = 0;

};

