#include "sa/txd.hpp"
#include <algorithm>
#include <cctype>

namespace sa {

static std::array<uint8_t, 3> c565(uint16_t c) {
    uint32_t r = (c >> 11) & 31;
    uint32_t g = (c >> 5) & 63;
    uint32_t b = c & 31;
    return {
        static_cast<uint8_t>((r << 3) | (r >> 2)),
        static_cast<uint8_t>((g << 2) | (g >> 4)),
        static_cast<uint8_t>((b << 3) | (b >> 2))
    };
}

static void color_block(std::span<const uint8_t> b, bool dxt1, std::array<Color4, 16>& out) {
    uint16_t c0 = static_cast<uint16_t>(b[0]) | (static_cast<uint16_t>(b[1]) << 8);
    uint16_t c1 = static_cast<uint16_t>(b[2]) | (static_cast<uint16_t>(b[3]) << 8);

    auto a = c565(c0);
    auto z = c565(c1);

    auto mix = [&](uint16_t p, uint16_t q, uint16_t d) -> Color4 {
        auto f = [&](size_t i) -> uint8_t {
            return static_cast<uint8_t>((static_cast<uint16_t>(a[i]) * p + static_cast<uint16_t>(z[i]) * q) / d);
        };
        return {f(0), f(1), f(2), 255};
    };

    std::array<Color4, 4> pal;
    if (c0 > c1 || !dxt1) {
        pal[0] = {a[0], a[1], a[2], 255};
        pal[1] = {z[0], z[1], z[2], 255};
        pal[2] = mix(2, 1, 3);
        pal[3] = mix(1, 2, 3);
    } else {
        pal[0] = {a[0], a[1], a[2], 255};
        pal[1] = {z[0], z[1], z[2], 255};
        pal[2] = mix(1, 1, 2);
        pal[3] = {0, 0, 0, 0};
    }

    uint32_t bits;
    std::memcpy(&bits, &b[4], 4);
    for (size_t i = 0; i < 16; ++i) {
        out[i] = pal[(bits >> (i * 2)) & 3];
    }
}

std::optional<std::vector<uint8_t>> decode_dxt(std::span<const uint8_t> data, size_t w, size_t h, uint8_t kind) {
    size_t bs = (kind == 1) ? 8 : 16;
    size_t bw = (w + 3) / 4;
    size_t bh = (h + 3) / 4;
    if (data.size() < bw * bh * bs) return std::nullopt;

    std::vector<uint8_t> out(w * h * 4, 0);
    std::array<Color4, 16> px{};

    for (size_t by = 0; by < bh; ++by) {
        for (size_t bx = 0; bx < bw; ++bx) {
            auto blk = data.subspan((by * bw + bx) * bs, bs);
            auto col = (kind == 1) ? blk : blk.subspan(8, 8);
            color_block(col, kind == 1, px);

            if (kind == 3) {
                for (size_t i = 0; i < 16; ++i) {
                    uint8_t n = (blk[i / 2] >> ((i % 2) * 4)) & 15;
                    px[i][3] = n * 17;
                }
            } else if (kind == 5) {
                uint32_t a0 = blk[0], a1 = blk[1];
                uint64_t bits = 0;
                for (size_t i = 0; i < 6; ++i) {
                    bits |= static_cast<uint64_t>(blk[2 + i]) << (8 * i);
                }
                for (size_t i = 0; i < 16; ++i) {
                    uint32_t k = (bits >> (3 * i)) & 7;
                    uint32_t alpha_val;
                    if (k == 0) alpha_val = a0;
                    else if (k == 1) alpha_val = a1;
                    else if (a0 > a1) alpha_val = ((8 - k) * a0 + (k - 1) * a1) / 7;
                    else if (k == 6) alpha_val = 0;
                    else if (k == 7) alpha_val = 255;
                    else alpha_val = ((6 - k) * a0 + (k - 1) * a1) / 5;
                    px[i][3] = static_cast<uint8_t>(alpha_val);
                }
            }

            for (size_t i = 0; i < 16; ++i) {
                size_t x = bx * 4 + i % 4;
                size_t y = by * 4 + i / 4;
                if (x < w && y < h) {
                    size_t out_idx = (y * w + x) * 4;
                    out[out_idx + 0] = px[i][0];
                    out[out_idx + 1] = px[i][1];
                    out[out_idx + 2] = px[i][2];
                    out[out_idx + 3] = px[i][3];
                }
            }
        }
    }

    return out;
}

static std::optional<std::vector<uint8_t>> decode_plain(std::span<const uint8_t> data, size_t w, size_t h, uint32_t fmt, uint8_t depth) {
    size_t n = w * h;
    std::vector<uint8_t> out;
    out.reserve(n * 4);

    uint32_t mask = fmt & 0xF00u;
    if ((mask == 0x500 || mask == 0x600) && (depth == 32 || data.size() >= n * 4)) {
        if (data.size() < n * 4) return std::nullopt;
        uint8_t a0 = data[3];
        bool vary = false;
        for (size_t i = 0; i < n; ++i) {
            if (data[i * 4 + 3] != a0) { vary = true; break; }
        }
        bool keep_alpha = (mask == 0x500) || vary;
        for (size_t i = 0; i < n; ++i) {
            out.push_back(data[i * 4 + 2]);
            out.push_back(data[i * 4 + 1]);
            out.push_back(data[i * 4 + 0]);
            out.push_back(keep_alpha ? data[i * 4 + 3] : 255);
        }
    } else if (mask == 0x600) {
        if (data.size() < n * 3) return std::nullopt;
        for (size_t i = 0; i < n; ++i) {
            out.push_back(data[i * 3 + 2]);
            out.push_back(data[i * 3 + 1]);
            out.push_back(data[i * 3 + 0]);
            out.push_back(255);
        }
    } else if (mask == 0x100 || mask == 0x200 || mask == 0x300 || mask == 0xA00) {
        if (data.size() < n * 2) return std::nullopt;
        auto s5 = [](uint16_t v) -> uint8_t {
            return static_cast<uint8_t>((v << 3) | (v >> 2));
        };
        for (size_t i = 0; i < n; ++i) {
            uint16_t c = static_cast<uint16_t>(data[i * 2]) | (static_cast<uint16_t>(data[i * 2 + 1]) << 8);
            if (mask == 0x100) {
                out.push_back(s5((c >> 10) & 31));
                out.push_back(s5((c >> 5) & 31));
                out.push_back(s5(c & 31));
                out.push_back((c & 0x8000) ? 255 : 0);
            } else if (mask == 0x200) {
                auto k = c565(c);
                out.push_back(k[0]);
                out.push_back(k[1]);
                out.push_back(k[2]);
                out.push_back(255);
            } else if (mask == 0x300) {
                out.push_back(static_cast<uint8_t>(((c >> 8) & 15) * 17));
                out.push_back(static_cast<uint8_t>(((c >> 4) & 15) * 17));
                out.push_back(static_cast<uint8_t>((c & 15) * 17));
                out.push_back(static_cast<uint8_t>(((c >> 12) & 15) * 17));
            } else {
                out.push_back(s5((c >> 10) & 31));
                out.push_back(s5((c >> 5) & 31));
                out.push_back(s5(c & 31));
                out.push_back(255);
            }
        }
    } else {
        return std::nullopt;
    }

    return out;
}

std::optional<Image> parse_raster(std::span<const uint8_t> d) {
    ByteReader r(d);
    auto platform_opt = r.u32();
    if (!platform_opt || !r.u32()) return std::nullopt;
    uint32_t platform = *platform_opt;

    auto name_bytes = r.bytes(32);
    if (!name_bytes || !r.skip(32)) return std::nullopt;

    size_t name_len = 0;
    while (name_len < 32 && (*name_bytes)[name_len] != 0) {
        ++name_len;
    }
    std::string name(reinterpret_cast<const char*>(name_bytes->data()), name_len);
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    auto fmt_opt = r.u32();
    auto d3d_opt = r.u32();
    auto w_opt = r.u16();
    auto h_opt = r.u16();
    auto depth_opt = r.u8();
    auto levels_opt = r.u8();
    auto ty_opt = r.u8();
    auto comp_opt = r.u8();

    if (!fmt_opt || !d3d_opt || !w_opt || !h_opt || !depth_opt || !levels_opt || !ty_opt || !comp_opt) {
        return std::nullopt;
    }

    uint32_t fmt = *fmt_opt;
    uint32_t d3d = *d3d_opt;
    size_t w = *w_opt;
    size_t h = *h_opt;
    uint8_t depth = *depth_opt;
    uint8_t comp = *comp_opt;

    if (w == 0 || h == 0 || w > 4096 || h > 4096) return std::nullopt;

    std::optional<std::span<const uint8_t>> palette;
    if (fmt & 0x2000) {
        palette = r.bytes(256 * 4);
        if (!palette) return std::nullopt;
    } else if (fmt & 0x4000) {
        palette = r.bytes(16 * 4);
        if (!palette) return std::nullopt;
    }

    auto size_opt = r.u32();
    if (!size_opt) return std::nullopt;
    auto data_opt = r.bytes(*size_opt);
    if (!data_opt) return std::nullopt;
    auto data = *data_opt;

    uint8_t dxt = 0;
    if (platform == 9) {
        char fourcc[5] = {0};
        std::memcpy(fourcc, &d3d, 4);
        if (std::strcmp(fourcc, "DXT1") == 0) dxt = 1;
        else if (std::strcmp(fourcc, "DXT2") == 0 || std::strcmp(fourcc, "DXT3") == 0) dxt = 3;
        else if (std::strcmp(fourcc, "DXT4") == 0 || std::strcmp(fourcc, "DXT5") == 0) dxt = 5;
    } else if (platform == 8) {
        if (comp == 1) dxt = 1;
        else if (comp == 3) dxt = 3;
        else if (comp == 5) dxt = 5;
    } else {
        return std::nullopt;
    }

    std::vector<uint8_t> rgba;
    if (dxt != 0) {
        auto dec = decode_dxt(data, w, h, dxt);
        if (!dec) return std::nullopt;
        rgba = std::move(*dec);
    } else if (palette.has_value()) {
        const auto& pal = *palette;
        size_t n = w * h;
        rgba.reserve(n * 4);
        if (fmt & 0x4000) {
            for (size_t i = 0; i < n; ++i) {
                uint8_t b = (i / 2 < data.size()) ? data[i / 2] : 0;
                size_t pal_idx = (b >> ((i % 2) * 4)) & 15;
                if (pal_idx * 4 + 3 < pal.size()) {
                    rgba.push_back(pal[pal_idx * 4 + 0]);
                    rgba.push_back(pal[pal_idx * 4 + 1]);
                    rgba.push_back(pal[pal_idx * 4 + 2]);
                    rgba.push_back(pal[pal_idx * 4 + 3]);
                } else {
                    rgba.insert(rgba.end(), {0, 0, 0, 255});
                }
            }
        } else {
            if (data.size() < n) return std::nullopt;
            for (size_t i = 0; i < n; ++i) {
                size_t pal_idx = data[i];
                if (pal_idx * 4 + 3 < pal.size()) {
                    rgba.push_back(pal[pal_idx * 4 + 0]);
                    rgba.push_back(pal[pal_idx * 4 + 1]);
                    rgba.push_back(pal[pal_idx * 4 + 2]);
                    rgba.push_back(pal[pal_idx * 4 + 3]);
                } else {
                    rgba.insert(rgba.end(), {0, 0, 0, 255});
                }
            }
        }
    } else if (platform == 9 && (d3d == 21 || d3d == 22 || d3d == 25 || d3d == 23 || d3d == 26)) {
        uint32_t f;
        if (d3d == 21) f = 0x500;
        else if (d3d == 22) f = 0x600;
        else if (d3d == 25) f = 0x100;
        else if (d3d == 23) f = 0x200;
        else f = 0x300;
        auto dec = decode_plain(data, w, h, f, depth);
        if (!dec) return std::nullopt;
        rgba = std::move(*dec);
    } else {
        auto dec = decode_plain(data, w, h, fmt, depth);
        if (!dec) return std::nullopt;
        rgba = std::move(*dec);
    }

    bool alpha = false;
    for (size_t i = 3; i < rgba.size(); i += 4) {
        if (rgba[i] < 250) {
            alpha = true;
            break;
        }
    }

    return Image{name, w, h, std::move(rgba), alpha};
}

std::optional<std::vector<Image>> parse_txd(std::span<const uint8_t> d) {
    auto pair = chunk_at(d, 0);
    if (!pair || pair->first.ty != RW_TEXDICT) return std::nullopt;

    auto kids = pair->first.children();
    if (kids.empty() || kids.front().ty != RW_STRUCT) return std::nullopt;

    std::vector<Image> images;
    for (const auto& k : kids) {
        if (k.ty == RW_RASTER) {
            for (const auto& s : k.children()) {
                if (s.ty == RW_STRUCT) {
                    if (auto img = parse_raster(s.data)) {
                        images.push_back(std::move(*img));
                    }
                }
            }
        }
    }
    return images;
}

}
