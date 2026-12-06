#pragma once

#include "D3D12Context.h"
extern D3D12Context context;

class D3D12FXAA
{
public:
    static constexpr UINT FRAME_COUNT = D3D12Context::FRAME_COUNT;

    void Init(
        UINT fxaaSrvBaseIndex,
        UINT width, UINT height,
        ID3DBlob* vertexShader, ID3DBlob* pixelShader
    );
    void Execute();

    void CreateOutputResource(UINT width, UINT height);
    void CreateRootSig();
    void CreatePSO(ID3DBlob* vertexShader, ID3DBlob* pixelShader);

    void CreateConstantBuffers();
    void UpdateConstantBuffers();

    D3D12_CPU_DESCRIPTOR_HANDLE GetSceneColorRTV() const { return m_sceneColorRTVs[context.GetFrameIndex()]; };

private:
    struct alignas(256) FXAAConstants
    {
        uint32_t sceneColorIndex;
        XMFLOAT2 inverseScreenSize;
        float padding;
    };

    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;

    ComPtr<ID3D12Resource> m_sceneColorTextures[FRAME_COUNT];

    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    D3D12_CPU_DESCRIPTOR_HANDLE m_sceneColorRTVs[FRAME_COUNT] = {};
    UINT m_sceneColorSrvIndices[FRAME_COUNT] = {};

    ComPtr<ID3D12Resource> m_constantBuffers[FRAME_COUNT];
    void* m_constantBufferMapped[FRAME_COUNT] = {};

    D3D12_GPU_DESCRIPTOR_HANDLE m_srvTableBase = {};

    UINT m_width = 0;
    UINT m_height = 0;
};