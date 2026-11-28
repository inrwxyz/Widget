#pragma once

#include "../core/types.hpp"
#include "../core/win_raii.hpp"

#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <filesystem>
#include <string>
#include <unordered_map>

namespace inex {

[[nodiscard]] inline D2D1_COLOR_F ToD2DColor(ColorRgba c, float alphaMul = 1.0f) noexcept {
    return D2D1::ColorF(c.r, c.g, c.b, c.a * alphaMul);
}

class D2dContext {
public:
    D2dContext() = default;
    ~D2dContext() = default;

    D2dContext(const D2dContext&) = delete;
    D2dContext& operator=(const D2dContext&) = delete;

    [[nodiscard]] bool Initialize();

    [[nodiscard]] ID2D1Factory1* d2dFactory() const noexcept { return d2dFactory_.Get(); }
    [[nodiscard]] IDWriteFactory* dwriteFactory() const noexcept { return dwriteFactory_.Get(); }
    [[nodiscard]] IWICImagingFactory* wicFactory() const noexcept { return wicFactory_.Get(); }

    // Loads and downscales an image safely (up to maxEdge px) as 32bpp PBGRA WIC bitmap, cached by path.
    [[nodiscard]] ComPtr<IWICBitmapSource> LoadCachedWicImage(const std::string& utf8Path,
                                                              UINT maxEdge = 320);
    void InvalidateImageCache(const std::string& utf8Path);
    void TrimCache() noexcept { imageCache_.clear(); }

    // Creates a crisp monochrome coupon/calendar HICON using 32bpp DIBV5 alpha mask.
    [[nodiscard]] UniqueIcon CreateAppIcon(int sizePx) const;

private:
    ComPtr<ID2D1Factory1> d2dFactory_;
    ComPtr<IDWriteFactory> dwriteFactory_;
    ComPtr<IWICImagingFactory> wicFactory_;

    struct CachedWic {
        std::filesystem::file_time_type lastWrite{};
        ComPtr<IWICBitmapSource> source;
    };
    std::unordered_map<std::string, CachedWic> imageCache_;
};

} // namespace inex
