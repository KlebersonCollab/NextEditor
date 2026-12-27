#include "platform/live_texture.h"
#include "platform/host.h"
#include <cstring>
#include <d3d11.h>

namespace next {

LiveTexture::~LiveTexture() { Clear(); }

bool LiveTexture::IsLost() const { return m_view && m_card != Host::Card(); }

void LiveTexture::Clear() {
    if (m_view) m_view->Release();
    if (m_texture) m_texture->Release();
    m_view = nullptr, m_texture = nullptr, m_width = m_height = 0;
}

bool LiveTexture::Update(const Host& host, const unsigned char* pixels, uint32_t width, uint32_t height) {
    auto* device = static_cast<ID3D11Device*>(host.Device());
    auto* context = static_cast<ID3D11DeviceContext*>(host.Context());
    if (width != m_width || height != m_height || IsLost()) {
        Clear();
        const D3D11_TEXTURE2D_DESC description{.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0},
                                               .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE, .MiscFlags = 0};
        if (FAILED(device->CreateTexture2D(&description, nullptr, &m_texture)) || FAILED(device->CreateShaderResourceView(m_texture, nullptr, &m_view))) return Clear(), false;
        m_width = width, m_height = height, m_card = Host::Card();
    }
    D3D11_MAPPED_SUBRESOURCE target{};
    if (FAILED(context->Map(m_texture, 0, D3D11_MAP_WRITE_DISCARD, 0, &target))) return false;
    const size_t row = size_t{width} * 4;
    for (size_t y = 0; y < height; ++y) std::memcpy(static_cast<unsigned char*>(target.pData) + y * target.RowPitch, pixels + y * row, row);
    context->Unmap(m_texture, 0);
    return true;
}

} // namespace next
