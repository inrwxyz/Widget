#include "d2d_context.hpp"
#include "../core/countdown_math.hpp"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace inex {

bool D2dContext::Initialize() {
    D2D1_FACTORY_OPTIONS opts{};
#if defined(_DEBUG)
    opts.debugLevel = D2D1_DEBUG_LEVEL_WARNING;
#endif
    if (FAILED(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, opts, d2dFactory_.GetAddressOf()))) {
        return false;
    }
    if (FAILED(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
        return false;
    }
    if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(wicFactory_.GetAddressOf())))) {
        if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(wicFactory_.GetAddressOf())))) {
            return false;
        }
    }
    return true;
}

ComPtr<IWICBitmapSource> D2dContext::LoadCachedWicImage(const std::string& utf8Path, UINT maxEdge) {
    if (utf8Path.empty() || !wicFactory_) return nullptr;

    const std::wstring widePath = Utf8ToUtf16(utf8Path);
    std::error_code ec;
    const std::filesystem::path fsPath(widePath);
    if (!std::filesystem::exists(fsPath, ec)) {
        return nullptr;
    }
    const auto mtime = std::filesystem::last_write_time(fsPath, ec);
    if (!ec) {
        if (auto it = imageCache_.find(utf8Path); it != imageCache_.end()) {
            if (it->second.lastWrite == mtime && it->second.source) {
                return it->second.source;
            }
        }
    }

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wicFactory_->CreateDecoderFromFilename(
            widePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return nullptr;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) {
        return nullptr;
    }

    UINT srcW = 0, srcH = 0;
    if (FAILED(frame->GetSize(&srcW, &srcH)) || srcW == 0 || srcH == 0) {
        return nullptr;
    }

    ComPtr<IWICBitmapSource> currentSource = frame;
    const UINT longest = std::max(srcW, srcH);
    if (longest > maxEdge && maxEdge > 0) {
        const double scale = static_cast<double>(maxEdge) / static_cast<double>(longest);
        const UINT dstW = std::max(1u, static_cast<UINT>(srcW * scale));
        const UINT dstH = std::max(1u, static_cast<UINT>(srcH * scale));
        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(wicFactory_->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(currentSource.Get(), dstW, dstH, WICBitmapInterpolationModeFant))) {
            currentSource = scaler;
        }
    }

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(wicFactory_->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(currentSource.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeMedianCut))) {
        return nullptr;
    }

    // Materialize into memory bitmap so the file handle isn't kept locked
    ComPtr<IWICBitmap> memBitmap;
    if (FAILED(wicFactory_->CreateBitmapFromSource(converter.Get(), WICBitmapCacheOnLoad, &memBitmap))) {
        return nullptr;
    }

    ComPtr<IWICBitmapSource> result = memBitmap;
    if (imageCache_.size() >= 8) {
        imageCache_.clear();
    }
    imageCache_[utf8Path] = CachedWic{mtime, result};
    return result;
}

void D2dContext::InvalidateImageCache(const std::string& utf8Path) {
    imageCache_.erase(utf8Path);
}

UniqueIcon D2dContext::CreateAppIcon(int sizePx) const {
    if (sizePx <= 0) sizePx = 32;
    if (HICON resIcon = reinterpret_cast<HICON>(::LoadImageW(
            ::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
            IMAGE_ICON, sizePx, sizePx, LR_DEFAULTCOLOR))) {
        return UniqueIcon{resIcon};
    }

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = sizePx;
    bi.bV5Height = -sizePx; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    ScreenDcGuard screenDc;
    UniqueBitmap colorBmp{::CreateDIBSection(
        screenDc.get(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0)};
    if (!colorBmp || !bits) return nullptr;

    // Fallback monochrome Widget Bento Grid squircle (#0C0C0C + #FFFFFF shapes)
    auto* px = static_cast<uint32_t*>(bits);
    const float sz = static_cast<float>(sizePx);

    auto sdRoundedBox = [](float pxX, float pxY, float cx, float cy, float hw, float hh, float r) noexcept -> float {
        const float dx = std::abs(pxX - cx) - (hw - r);
        const float dy = std::abs(pxY - cy) - (hh - r);
        const float out = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) - r;
        const float in = std::min(std::max(dx, dy), 0.0f);
        return out + in;
    };

    auto blendPx = [](uint32_t dst, uint32_t src, float cov) noexcept -> uint32_t {
        if (cov <= 0.0f) return dst;
        cov = std::clamp(cov, 0.0f, 1.0f);
        const float sr = static_cast<float>((src >> 16) & 0xFFu);
        const float sg = static_cast<float>((src >> 8) & 0xFFu);
        const float sb = static_cast<float>(src & 0xFFu);
        const float sa = static_cast<float>((src >> 24) & 0xFFu);

        const float dr = static_cast<float>((dst >> 16) & 0xFFu);
        const float dg = static_cast<float>((dst >> 8) & 0xFFu);
        const float db = static_cast<float>(dst & 0xFFu);
        const float da = static_cast<float>((dst >> 24) & 0xFFu);

        const float outA = sa * cov + da * (1.0f - cov);
        if (outA < 1.0f) return 0;
        const auto ch = [cov](float s, float d) noexcept -> uint32_t {
            return static_cast<uint32_t>(std::clamp(s * cov + d * (1.0f - cov), 0.0f, 255.0f));
        };
        return (static_cast<uint32_t>(std::clamp(outA, 0.0f, 255.0f)) << 24) |
               (ch(sr, dr) << 16) | (ch(sg, dg) << 8) | ch(sb, db);
    };

    const float sqHalf = sz * 0.47f;
    const float sqRad = sz * 0.22f;

    for (int y = 0; y < sizePx; ++y) {
        for (int x = 0; x < sizePx; ++x) {
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;

            uint32_t col = 0;
            const float dBg = sdRoundedBox(fx, fy, sz * 0.5f, sz * 0.5f, sqHalf, sqHalf, sqRad);
            col = blendPx(col, 0xFF0C0C0Cu, 0.5f - dBg);

            const float dLeft = sdRoundedBox(fx, fy, sz * 0.275f, sz * 0.50f, sz * 0.095f, sz * 0.27f, sz * 0.095f);
            col = blendPx(col, 0xFFFFFFFFu, 0.5f - dLeft);

            const float dTop = sdRoundedBox(fx, fy, sz * 0.625f, sz * 0.345f, sz * 0.195f, sz * 0.115f, sz * 0.08f);
            col = blendPx(col, 0xFFFFFFFFu, 0.5f - dTop);

            const float dMid = sdRoundedBox(fx, fy, sz * 0.515f, sz * 0.645f, sz * 0.085f, sz * 0.125f, sz * 0.055f);
            col = blendPx(col, 0xFFFFFFFFu, 0.5f - dMid);

            const float dCir = std::hypot(fx - sz * 0.725f, fy - sz * 0.645f) - (sz * 0.115f);
            col = blendPx(col, 0xFFFFFFFFu, 0.5f - dCir);

            px[y * sizePx + x] = col;
        }
    }

    UniqueBitmap maskBmp{::CreateBitmap(sizePx, sizePx, 1, 1, nullptr)};
    if (!maskBmp) return nullptr;

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp.get();
    ii.hbmColor = colorBmp.get();
    return UniqueIcon{::CreateIconIndirect(&ii)};
}

} // namespace inex
