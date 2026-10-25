#include "sa/rw.hpp"
#include <algorithm>
#include <cctype>

namespace sa {

constexpr uint32_t RW_TRISTRIP = 0x01;
constexpr uint32_t RW_PRELIT   = 0x08;
constexpr uint32_t RW_TEXTURED = 0x04;
constexpr uint32_t RW_TEXTURED2= 0x80;
constexpr uint32_t RW_NATIVE   = 0x01000000;

std::optional<std::pair<RwChunk, size_t>> chunk_at(std::span<const uint8_t> d, size_t off) {
    if (off + 12 > d.size()) return std::nullopt;
    uint32_t ty, size, ver;
    std::memcpy(&ty, &d[off], 4);
    std::memcpy(&size, &d[off + 4], 4);
    std::memcpy(&ver, &d[off + 8], 4);

    size_t end = off + 12 + size;
    if (end > d.size() || end < off) return std::nullopt;

    return std::pair{RwChunk{ty, rw_lib_version(ver), d.subspan(off + 12, size)}, end};
}

std::vector<RwChunk> RwChunk::children() const {
    std::vector<RwChunk> out;
    size_t off = 0;
    while (auto next = chunk_at(data, off)) {
        out.push_back(next->first);
        off = next->second;
    }
    return out;
}

std::optional<RwChunk> RwChunk::child(uint32_t target_ty) const {
    size_t off = 0;
    while (auto next = chunk_at(data, off)) {
        if (next->first.ty == target_ty) {
            return next->first;
        }
        off = next->second;
    }
    return std::nullopt;
}

std::string RwChunk::string() const {
    size_t len = 0;
    while (len < data.size() && data[len] != 0) {
        ++len;
    }
    std::string s(reinterpret_cast<const char*>(data.data()), len);
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static void strip_to_list(std::span<const uint32_t> strip, std::vector<uint32_t>& out) {
    if (strip.size() < 3) return;
    for (size_t i = 2; i < strip.size(); ++i) {
        uint32_t a = strip[i - 2], b = strip[i - 1], c = strip[i];
        if (a == b || b == c || a == c) continue;
        if (i % 2 == 0) {
            out.push_back(a); out.push_back(b); out.push_back(c);
        } else {
            out.push_back(b); out.push_back(a); out.push_back(c);
        }
    }
}

static std::optional<Material> parse_material(const RwChunk& c) {
    auto s = c.child(RW_STRUCT);
    if (!s) return std::nullopt;

    ByteReader r(s->data);
    if (!r.u32()) return std::nullopt;
    auto col_bytes = r.bytes(4);
    if (!col_bytes) return std::nullopt;
    if (!r.u32()) return std::nullopt;
    auto textured_opt = r.u32();
    if (!textured_opt) return std::nullopt;
    bool textured = (*textured_opt != 0);

    std::optional<std::string> texture;
    if (textured) {
        if (auto tex_chunk = c.child(RW_TEXTURE)) {
            for (const auto& k : tex_chunk->children()) {
                if (k.ty == RW_STRING) {
                    texture = k.string();
                    break;
                }
            }
        }
    }

    std::array<float, 3> surface = {1.0f, 0.0f, 1.0f};
    if (s->ver >= 0x30400) {
        auto a = r.f32(), sp = r.f32(), d = r.f32();
        if (a && sp && d) {
            surface = {*a, *sp, *d};
        }
    }

    Color4 col = {(*col_bytes)[0], (*col_bytes)[1], (*col_bytes)[2], (*col_bytes)[3]};
    return Material{col, texture, surface};
}

std::optional<Geometry> parse_geometry(const RwChunk& c) {
    auto s = c.child(RW_STRUCT);
    if (!s) return std::nullopt;

    ByteReader r(s->data);
    auto format_opt = r.u32();
    auto ntri_opt = r.u32();
    auto nvert_opt = r.u32();
    auto nmorph_opt = r.u32();

    if (!format_opt || !ntri_opt || !nvert_opt || !nmorph_opt) return std::nullopt;
    uint32_t format = *format_opt;
    size_t ntri = *ntri_opt;
    size_t nvert = *nvert_opt;
    size_t nmorph = *nmorph_opt;

    if ((format & RW_NATIVE) != 0) return std::nullopt;

    uint32_t flags = format & 0xFF00FFFFu;
    size_t nsets = (format >> 16) & 0xFFu;
    if (nsets == 0) {
        nsets = (flags & RW_TEXTURED2) ? 2 : ((flags & RW_TEXTURED) ? 1 : 0);
    }

    if (c.ver < 0x34000) {
        if (!r.skip(12)) return std::nullopt;
    }

    Geometry g;
    g.modulate = (flags & 0x40u) != 0;

    if (flags & RW_PRELIT) {
        auto col_bytes = r.bytes(nvert * 4);
        if (!col_bytes) return std::nullopt;
        g.color.reserve(nvert);
        for (size_t i = 0; i < nvert; ++i) {
            g.color.push_back({(*col_bytes)[i * 4], (*col_bytes)[i * 4 + 1], (*col_bytes)[i * 4 + 2], (*col_bytes)[i * 4 + 3]});
        }
    }

    for (size_t set = 0; set < nsets; ++set) {
        auto uv_bytes = r.bytes(nvert * 8);
        if (!uv_bytes) return std::nullopt;
        if (set == 0) {
            g.uv.reserve(nvert);
            for (size_t i = 0; i < nvert; ++i) {
                float u, v;
                std::memcpy(&u, &(*uv_bytes)[i * 8], 4);
                std::memcpy(&v, &(*uv_bytes)[i * 8 + 4], 4);
                g.uv.push_back({u, v});
            }
        }
    }

    struct TriEntry {
        uint32_t idx[3];
        size_t mat;
    };
    std::vector<TriEntry> tris;
    tris.reserve(ntri);
    for (size_t i = 0; i < ntri; ++i) {
        auto a = r.u16(), b = r.u16(), cc = r.u16(), m = r.u16();
        if (!a || !b || !cc || !m) return std::nullopt;
        tris.push_back({{*b, *a, *cc}, static_cast<size_t>(*m)});
    }

    if (nmorph > 0) {
        if (!r.skip(16)) return std::nullopt;
        auto has_v_opt = r.u32();
        auto has_n_opt = r.u32();
        if (!has_v_opt || !has_n_opt) return std::nullopt;

        bool has_v = (*has_v_opt != 0);
        bool has_n = (*has_n_opt != 0);

        if (has_v) {
            auto pos_bytes = r.bytes(nvert * 12);
            if (!pos_bytes) return std::nullopt;
            g.pos.reserve(nvert);
            for (size_t i = 0; i < nvert; ++i) {
                float x, y, z;
                std::memcpy(&x, &(*pos_bytes)[i * 12], 4);
                std::memcpy(&y, &(*pos_bytes)[i * 12 + 4], 4);
                std::memcpy(&z, &(*pos_bytes)[i * 12 + 8], 4);
                g.pos.push_back({x, y, z});
            }
        }
        if (has_n) {
            auto norm_bytes = r.bytes(nvert * 12);
            if (!norm_bytes) return std::nullopt;
            g.normal.reserve(nvert);
            for (size_t i = 0; i < nvert; ++i) {
                float x, y, z;
                std::memcpy(&x, &(*norm_bytes)[i * 12], 4);
                std::memcpy(&y, &(*norm_bytes)[i * 12 + 4], 4);
                std::memcpy(&z, &(*norm_bytes)[i * 12 + 8], 4);
                g.normal.push_back({x, y, z});
            }
        }
    }

    if (g.pos.size() != nvert) return std::nullopt;
    if (g.uv.size() != nvert) g.uv.assign(nvert, Vec2{0.0f, 0.0f});

    if (auto ml = c.child(RW_MATLIST)) {
        if (auto mls = ml->child(RW_STRUCT)) {
            ByteReader mr(mls->data);
            if (auto n_opt = mr.u32()) {
                size_t n = *n_opt;
                std::vector<int32_t> refs;
                refs.reserve(n);
                for (size_t i = 0; i < n; ++i) {
                    if (auto u = mr.u32()) refs.push_back(static_cast<int32_t>(*u));
                    else return std::nullopt;
                }

                std::vector<Material> mats;
                for (const auto& k : ml->children()) {
                    if (k.ty == RW_MATERIAL) {
                        if (auto m = parse_material(k)) {
                            mats.push_back(std::move(*m));
                        }
                    }
                }

                size_t next_mat = 0;
                for (int32_t rf : refs) {
                    if (rf >= 0 && static_cast<size_t>(rf) < g.materials.size()) {
                        g.materials.push_back(g.materials[rf]);
                    } else if (next_mat < mats.size()) {
                        g.materials.push_back(mats[next_mat++]);
                    } else {
                        g.materials.push_back(Material{{255, 255, 255, 255}, std::nullopt, {1.0f, 0.0f, 1.0f}});
                    }
                }
            }
        }
    }

    if (g.materials.empty()) {
        g.materials.push_back(Material{{255, 255, 255, 255}, std::nullopt, {1.0f, 0.0f, 1.0f}});
    }
    g.parts.resize(g.materials.size());

    if (auto ext = c.child(RW_EXTENSION)) {
        if (auto fx = ext->child(RW_TWODFX)) {
            ByteReader fx_r(fx->data);
            if (auto n_opt = fx_r.u32()) {
                size_t n = std::min<size_t>(*n_opt, 512);
                for (size_t i = 0; i < n; ++i) {
                    auto x = fx_r.f32(), y = fx_r.f32(), z = fx_r.f32();
                    auto ty = fx_r.u32(), size = fx_r.u32();
                    if (!x || !y || !z || !ty || !size) break;
                    auto data = fx_r.bytes(*size);
                    if (!data) break;
                    if (*ty == 0 && data->size() >= 16 && std::isfinite(*x) && std::isfinite(*y) && std::isfinite(*z)) {
                        float corona;
                        std::memcpy(&corona, &(*data)[12], 4);
                        g.lights.push_back({Vec3{*x, *y, *z}, Color4{(*data)[0], (*data)[1], (*data)[2], (*data)[3]}, corona});
                    }
                }
            }
        }
        if (auto nc = ext->child(RW_NIGHT_COLORS)) {
            ByteReader nc_r(nc->data);
            if (auto flag = nc_r.u32(); flag && *flag != 0) {
                if (auto b = nc_r.bytes(nvert * 4)) {
                    g.night.reserve(nvert);
                    for (size_t i = 0; i < nvert; ++i) {
                        g.night.push_back({(*b)[i * 4], (*b)[i * 4 + 1], (*b)[i * 4 + 2], (*b)[i * 4 + 3]});
                    }
                }
            }
        }
    }

    bool used_binmesh = false;
    if (auto ext = c.child(RW_EXTENSION)) {
        if (auto bm = ext->child(RW_BINMESH)) {
            ByteReader br(bm->data);
            auto kind_opt = br.u32();
            auto nmesh_opt = br.u32();
            auto total_opt = br.u32();
            if (kind_opt && nmesh_opt && total_opt) {
                bool ok = true;
                std::vector<std::vector<uint32_t>> parts(g.materials.size());
                for (size_t m = 0; m < *nmesh_opt; ++m) {
                    auto ni = br.u32(), mi = br.u32();
                    if (!ni || !mi) { ok = false; break; }
                    auto raw = br.bytes(*ni * 4);
                    if (!raw) { ok = false; break; }

                    std::vector<uint32_t> idx(*ni);
                    for (size_t i = 0; i < *ni; ++i) {
                        std::memcpy(&idx[i], &(*raw)[i * 4], 4);
                        if (idx[i] >= nvert) { ok = false; break; }
                    }
                    if (!ok) break;
                    if (*mi >= parts.size()) { ok = false; break; }

                    if (*kind_opt & RW_TRISTRIP) {
                        strip_to_list(idx, parts[*mi]);
                    } else {
                        parts[*mi].insert(parts[*mi].end(), idx.begin(), idx.end());
                    }
                }
                if (ok) {
                    g.parts = std::move(parts);
                    used_binmesh = true;
                }
            }
        }
    }

    if (!used_binmesh) {
        for (const auto& tri : tris) {
            if (tri.idx[0] >= nvert || tri.idx[1] >= nvert || tri.idx[2] >= nvert) continue;
            size_t m = std::min(tri.mat, g.parts.size() - 1);
            g.parts[m].push_back(tri.idx[0]);
            g.parts[m].push_back(tri.idx[1]);
            g.parts[m].push_back(tri.idx[2]);
        }
    }

    return g;
}

std::pair<Vec3, float> Model::bounds() const {
    Vec3 lo{1e30f, 1e30f, 1e30f};
    Vec3 hi{-1e30f, -1e30f, -1e30f};

    for (const auto& g : geoms) {
        for (const auto& p : g.pos) {
            lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
        }
    }

    if (lo.x > hi.x) return {Vec3{0, 0, 0}, 0.0f};

    Vec3 center{(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f};
    float dx = hi.x - center.x;
    float dy = hi.y - center.y;
    float dz = hi.z - center.z;
    float radius = std::sqrt(dx * dx + dy * dy + dz * dz);
    return {center, radius};
}

static std::optional<std::pair<std::vector<FrameMatrix>, std::vector<std::string>>> parse_frames(const RwChunk& c) {
    auto s = c.child(RW_STRUCT);
    if (!s) return std::nullopt;

    ByteReader r(s->data);
    auto n_opt = r.u32();
    if (!n_opt) return std::nullopt;
    size_t n = *n_opt;

    std::vector<FrameMatrix> local;
    std::vector<int32_t> parent;
    local.reserve(n);
    parent.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        FrameMatrix m{};
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 3; ++col) {
                auto v = r.f32();
                if (!v) return std::nullopt;
                m[row][col] = *v;
            }
        }
        auto p = r.u32();
        if (!p || !r.u32()) return std::nullopt;
        local.push_back(m);
        parent.push_back(static_cast<int32_t>(*p));
    }

    std::vector<std::string> names;
    names.reserve(n);
    for (const auto& k : c.children()) {
        if (k.ty == RW_EXTENSION) {
            if (auto name_chunk = k.child(RW_NODE_NAME)) {
                names.push_back(name_chunk->string());
            } else {
                names.push_back("");
            }
        }
    }
    while (names.size() < n) names.push_back("");

    std::vector<FrameMatrix> world;
    world.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        FrameMatrix m = local[i];
        int32_t p = parent[i];
        if (p >= 0 && static_cast<size_t>(p) < i) {
            const auto& pm = world[p];
            auto xf = [&](const std::array<float, 3>& v, bool translate) -> std::array<float, 3> {
                std::array<float, 3> o{};
                for (int k = 0; k < 3; ++k) {
                    o[k] = v[0] * pm[0][k] + v[1] * pm[1][k] + v[2] * pm[2][k] + (translate ? pm[3][k] : 0.0f);
                }
                return o;
            };
            world.push_back({xf(m[0], false), xf(m[1], false), xf(m[2], false), xf(m[3], true)});
        } else {
            world.push_back(m);
        }
    }

    return std::pair{std::move(world), std::move(names)};
}

std::optional<Model> parse_dff(std::span<const uint8_t> d) {
    auto clump_pair = chunk_at(d, 0);
    if (!clump_pair || clump_pair->first.ty != RW_CLUMP) return std::nullopt;
    const auto& clump = clump_pair->first;

    std::vector<FrameMatrix> frames;
    std::vector<std::string> names;
    if (auto fl = clump.child(RW_FRAMELIST)) {
        if (auto res = parse_frames(*fl)) {
            frames = std::move(res->first);
            names = std::move(res->second);
        }
    }

    std::vector<std::optional<Geometry>> geoms;
    if (auto gl = clump.child(RW_GEOMLIST)) {
        for (const auto& k : gl->children()) {
            if (k.ty == RW_GEOMETRY) {
                geoms.push_back(parse_geometry(k));
            }
        }
    }

    Model model;
    std::vector<bool> used(geoms.size(), false);

    for (const auto& a : clump.children()) {
        if (a.ty != RW_ATOMIC) continue;
        auto s = a.child(RW_STRUCT);
        if (!s) continue;
        ByteReader r(s->data);
        auto fi = r.u32(), gi = r.u32();
        if (!fi || !gi) continue;
        size_t f_idx = *fi, g_idx = *gi;

        const std::string& name = (f_idx < names.size()) ? names[f_idx] : "";
        if (name.find("_dam") != std::string::npos ||
            (name.size() >= 4 && name.compare(name.size() - 4, 4, "_vlo") == 0) ||
            (name.size() >= 3 && name.compare(name.size() - 3, 3, "_lo") == 0)) {
            continue;
        }

        if (g_idx >= geoms.size() || !geoms[g_idx].has_value() || used[g_idx]) continue;
        used[g_idx] = true;

        Geometry g = *geoms[g_idx];
        if (f_idx < frames.size()) {
            const auto& m = frames[f_idx];
            for (auto& p : g.pos) {
                Vec3 v = p;
                p.x = v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0];
                p.y = v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1];
                p.z = v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2];
            }
            for (auto& n : g.normal) {
                Vec3 v = n;
                n.x = v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0];
                n.y = v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1];
                n.z = v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2];
            }
            for (auto& l : g.lights) {
                Vec3 v = l.pos;
                l.pos.x = v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0];
                l.pos.y = v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1];
                l.pos.z = v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2];
            }
        }
        model.geoms.push_back(std::move(g));
    }

    if (model.geoms.empty()) return std::nullopt;
    return model;
}

std::optional<std::pair<std::vector<AtomicPart>, std::vector<FrameInfo>>> dff_atomics(std::span<const uint8_t> d) {
    auto clump_pair = chunk_at(d, 0);
    if (!clump_pair || clump_pair->first.ty != RW_CLUMP) return std::nullopt;
    const auto& clump = clump_pair->first;

    std::vector<FrameMatrix> frames;
    std::vector<std::string> names;
    if (auto fl = clump.child(RW_FRAMELIST)) {
        if (auto res = parse_frames(*fl)) {
            frames = std::move(res->first);
            names = std::move(res->second);
        }
    }

    std::vector<std::optional<Geometry>> geoms;
    if (auto gl = clump.child(RW_GEOMLIST)) {
        for (const auto& k : gl->children()) {
            if (k.ty == RW_GEOMETRY) {
                geoms.push_back(parse_geometry(k));
            }
        }
    }

    std::vector<AtomicPart> out;
    for (const auto& a : clump.children()) {
        if (a.ty != RW_ATOMIC) continue;
        auto s = a.child(RW_STRUCT);
        if (!s) continue;
        ByteReader r(s->data);
        auto fi = r.u32(), gi = r.u32();
        if (!fi || !gi) continue;
        size_t f_idx = *fi, g_idx = *gi;

        if (g_idx >= geoms.size() || !geoms[g_idx].has_value()) continue;
        std::string frame_name = (f_idx < names.size()) ? names[f_idx] : "";
        FrameMatrix m = (f_idx < frames.size()) ? frames[f_idx] : FrameMatrix{{{1,0,0},{0,1,0},{0,0,1},{0,0,0}}};
        out.push_back({frame_name, m, *geoms[g_idx]});
    }

    std::vector<FrameInfo> all_frames;
    for (size_t i = 0; i < frames.size(); ++i) {
        std::string fn = (i < names.size()) ? names[i] : "";
        all_frames.push_back({fn, frames[i]});
    }

    return std::pair{std::move(out), std::move(all_frames)};
}

void transform(Geometry& g, const FrameMatrix& m) {
    for (auto& p : g.pos) {
        Vec3 v = p;
        p.x = v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0];
        p.y = v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1];
        p.z = v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2];
    }
    for (auto& n : g.normal) {
        Vec3 v = n;
        n.x = v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0];
        n.y = v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1];
        n.z = v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2];
    }
}

}
