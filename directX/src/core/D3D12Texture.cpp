#include "pch.h"
#include "D3D12Texture.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image/stb_image.h"

#include "D3D12Context.h"
extern D3D12Context context;

uint32_t g_textureIndex = 0;

D3D12Texture::D3D12Texture(std::string file_path) { init(file_path); }

void D3D12Texture::init(const std::string& file_path)
{
    int width, height, channels;
    unsigned char* imageData = stbi_load(file_path.c_str(), &width, &height, &channels, 4);
    if (!imageData) { std::cout << "Failed to load texture image!\n"; return; }
    UINT64 imageSize = static_cast<UINT64>(width) * height * 4;

    ComPtr<ID3D12Resource> textureResource;

    D3D12_RESOURCE_DESC textureDesc = {};
    textureDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    textureDesc.Alignment = 0;
    textureDesc.Width = width;
    textureDesc.Height = height;
    textureDesc.DepthOrArraySize = 1;
    textureDesc.MipLevels = 1;
    textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    textureDesc.SampleDesc.Count = 1;
    textureDesc.SampleDesc.Quality = 0;
    textureDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    textureDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

    D3D12_HEAP_PROPERTIES defaultHeapProps = {};
    defaultHeapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    context.GetDevice()->CreateCommittedResource(
        &defaultHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &textureDesc,
        D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr,
        IID_PPV_ARGS(&textureResource)
    );

    ComPtr<ID3D12Resource> textureResource_upload;

    UINT64 uploadBufferSize = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT ayakLayout;
    UINT numRows = 0;
    UINT64 rowSizeInBytes = 0;

    context.GetDevice()->GetCopyableFootprints(&textureDesc, 0, 1, 0, &ayakLayout, &numRows, &rowSizeInBytes, &uploadBufferSize);

    D3D12_HEAP_PROPERTIES uploadHeapProps = {};
    uploadHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

    D3D12_RESOURCE_DESC uploadBufferDesc = {};
    uploadBufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    uploadBufferDesc.Width = uploadBufferSize;
    uploadBufferDesc.Height = 1;
    uploadBufferDesc.DepthOrArraySize = 1;
    uploadBufferDesc.MipLevels = 1;
    uploadBufferDesc.Format = DXGI_FORMAT_UNKNOWN;
    uploadBufferDesc.SampleDesc.Count = 1;
    uploadBufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    context.GetDevice()->CreateCommittedResource(
        &uploadHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &uploadBufferDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&textureResource_upload)
    );

    UINT8* mappedUpload = nullptr;
    textureResource_upload->Map(0, nullptr, reinterpret_cast<void**>(&mappedUpload));
    for (UINT y = 0; y < numRows; ++y)
    {
        memcpy(
            mappedUpload + ayakLayout.Offset + y * ayakLayout.Footprint.RowPitch,
            imageData + y * width * 4,
            width * 4
        );
    }
    textureResource_upload->Unmap(0, nullptr);
    stbi_image_free(imageData);

    D3D12_TEXTURE_COPY_LOCATION dstLocation = {};
    dstLocation.pResource = textureResource.Get();
    dstLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dstLocation.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION srcLocation = {};
    srcLocation.pResource = textureResource_upload.Get();
    srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    srcLocation.PlacedFootprint = ayakLayout;

    context.GetCommandList()->CopyTextureRegion(&dstLocation, 0, 0, 0, &srcLocation, nullptr);

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = textureResource.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    context.GetCommandList()->ResourceBarrier(1, &barrier);

    m_textureResource = textureResource;
    m_uploadHeap = textureResource_upload;
    m_textureDesc = textureDesc;
    m_width = width;
    m_height = height;
    m_channels = channels;
}
