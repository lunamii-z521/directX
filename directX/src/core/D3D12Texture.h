#pragma once

class D3D12Texture
{
public:
    D3D12Texture(std::string file_path);

    ComPtr<ID3D12Resource> GetTextureResource() const { return m_textureResource; }

private:
    void init(const std::string& file_path);

private:
    ComPtr<ID3D12Resource> m_textureResource;
    ComPtr<ID3D12Resource> m_uploadHeap;
    D3D12_RESOURCE_DESC m_textureDesc;
    int m_width, m_height, m_channels;
};