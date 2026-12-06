#pragma once

#include "D3D12Context.h"
extern D3D12Context context;

class D3D12SSAO
{
public:
    static constexpr UINT FRAME_COUNT = D3D12Context::FRAME_COUNT;
    static constexpr UINT MAX_SAMPLES = 64; // tips: make sure it agrees with shaders

    void Init(
        UINT ssaoSrvBaseIndex,
        DXGI_FORMAT outputFormat,
        UINT width,
        UINT height,
        ID3DBlob* vertexShader,
        ID3DBlob* pixelShader
    );

    void Execute(
        UINT frameIndex,
        const XMFLOAT4X4& view,
        const XMFLOAT4X4& projection
    );

    void Resize(UINT width, UINT height);

    void CreateConstantBuffers();
    void UpdateConstants(UINT frameIndex, const XMFLOAT4X4& viewTransposed, const XMFLOAT4X4& projectionTransposed);

    UINT GetOutputSRVIndex(UINT frameIndex) const { return m_ssaoSrvIndices[frameIndex]; }

private:
    struct alignas(16) SSAOConstants
    {
        XMFLOAT4X4 view;
        XMFLOAT4X4 projection;

        uint32_t frameIndex;
        uint32_t sampleCount;
        float radius;
        float bias;

        float power;
        float intensity;
        float padding[2];

        XMFLOAT4 samples[MAX_SAMPLES];
    };

    void CreateOutputResources(UINT width, UINT height);

    void CreateRootSignature();
    void CreatePipelineState(
        ID3DBlob* vertexShader,
        ID3DBlob* pixelShader,
        DXGI_FORMAT outputFormat
    );

    void GenerateKernel();

private:
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12PipelineState> m_pipelineState;

    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;

    ComPtr<ID3D12Resource> m_ssaoTextures[FRAME_COUNT];

    D3D12_CPU_DESCRIPTOR_HANDLE m_ssaoRTVs[FRAME_COUNT] = {};
    UINT m_ssaoSrvIndices[FRAME_COUNT] = {};

    ComPtr<ID3D12Resource> m_constantBuffers[FRAME_COUNT];
    void* m_constantBufferMapped[FRAME_COUNT] = {};

    XMFLOAT4 m_kernel[MAX_SAMPLES] = {};

    D3D12_GPU_DESCRIPTOR_HANDLE m_srvTableBase = {};

    UINT m_width = 0;
    UINT m_height = 0;
};
