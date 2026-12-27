#pragma once
#include <cstdint>

struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;

namespace next {

class Host;

/// A picture on the GPU that changes in every frame.
class LiveTexture {
public:
    ~LiveTexture();
    /// Copies rows of RGBA that follow each other without gaps.
    bool Update(const Host& host, const unsigned char* pixels, uint32_t width, uint32_t height);
    /// For ImGui. Null before the first picture.
    void* View() const { return IsLost() ? nullptr : m_view; }
    /// The card was reset, and it needs its picture again.
    bool IsLost() const;
    uint32_t Width() const { return m_width; }
    uint32_t Height() const { return m_height; }

private:
    void Clear();
    ID3D11Texture2D* m_texture = nullptr;
    ID3D11ShaderResourceView* m_view = nullptr;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    uint32_t m_card = 0;
};

} // namespace next
