#include "sa/col.hpp"
#include <cstring>
#include <cmath>
#include <algorithm>

namespace sa {

namespace {

class Reader {
    std::span<const uint8_t> data;
    size_t pos = 0;

public:
    Reader(std::span<const uint8_t> d, size_t p = 0) : data(d), pos(p) {}

    size_t position() const { return pos; }

    std::optional<std::span<const uint8_t>> bytes(size_t n) {
        if (pos + n > data.size()) return std::nullopt;
        auto slice = data.subspan(pos, n);
        pos += n;
        return slice;
    }

    std::optional<uint8_t> u8() {
        auto b = bytes(1);
        if (!b) return std::nullopt;
        return (*b)[0];
    }

    std::optional<uint16_t> u16() {
        auto b = bytes(2);
        if (!b) return std::nullopt;
        return static_cast<uint16_t>((*b)[0] | ((*b)[1] << 8));
    }

    std::optional<uint32_t> u32() {
        auto b = bytes(4);
        if (!b) return std::nullopt;
        return static_cast<uint32_t>((*b)[0] | ((*b)[1] << 8) | ((*b)[2] << 16) | ((*b)[3] << 24));
    }

    std::optional<float> f32() {
        auto val = u32();
        if (!val) return std::nullopt;
        float f;
        std::memcpy(&f, &(*val), sizeof(f));
        if (!std::isfinite(f)) return std::nullopt;
        return f;
    }

    std::optional<Vec3> vector() {
        auto x = f32();
        auto y = f32();
        auto z = f32();
        if (!x || !y || !z) return std::nullopt;
        return Vec3{*x, *y, *z};
    }

    std::optional<Surface> surface() {
        auto mat = u8();
        auto flg = u8();
        auto brt = u8();
        auto lit = u8();
        if (!mat || !flg || !brt || !lit) return std::nullopt;
        return Surface{*mat, *flg, *brt, *lit};
    }

    std::optional<std::pair<Vec3, float>> sphere(bool old) {
        if (old) {
            auto r = f32();
            auto c = vector();
            if (!r || !c || *r < 0.0f) return std::nullopt;
            return std::make_pair(*c, *r);
        } else {
            auto c = vector();
            auto r = f32();
            if (!c || !r || *r < 0.0f) return std::nullopt;
            return std::make_pair(*c, *r);
        }
    }

    std::optional<std::vector<ColSphere>> spheres(size_t n, bool old) {
        auto raw = bytes(n * 20);
        if (!raw) return std::nullopt;
        Reader r(*raw);
        std::vector<ColSphere> out;
        out.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            auto s = r.sphere(old);
            auto surf = r.surface();
            if (!s || !surf) return std::nullopt;
            out.push_back(ColSphere{s->first, s->second, *surf});
        }
        return out;
    }

    std::optional<std::vector<ColBox>> boxes(size_t n) {
        auto raw = bytes(n * 28);
        if (!raw) return std::nullopt;
        Reader r(*raw);
        std::vector<ColBox> out;
        out.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            auto mn = r.vector();
            auto mx = r.vector();
            auto surf = r.surface();
            if (!mn || !mx || !surf) return std::nullopt;
            out.push_back(ColBox{*mn, *mx, *surf});
        }
        return out;
    }
};

static std::optional<Reader> section(std::span<const uint8_t> data, uint32_t offset, size_t n, size_t stride, size_t header) {
    if (n == 0) return Reader(data.subspan(0, 0));
    size_t start = static_cast<size_t>(offset) + 4;
    if (start < header) return std::nullopt;
    size_t total = n * stride;
    if (start + total > data.size()) return std::nullopt;
    return Reader(data.subspan(start, total));
}

static std::optional<ColModel> parse_model(std::span<const uint8_t> data, uint8_t version) {
    bool old = (version == 1);
    Reader r(data, 8);

    auto name_bytes = r.bytes(22);
    if (!name_bytes) return std::nullopt;
    size_t len = 0;
    while (len < 22 && (*name_bytes)[len] != 0) ++len;
    std::string name(reinterpret_cast<const char*>(name_bytes->data()), len);

    auto model_id = r.u16();
    if (!model_id) return std::nullopt;

    ColBounds bounds;
    if (old) {
        auto sph = r.sphere(true);
        auto mn = r.vector();
        auto mx = r.vector();
        if (!sph || !mn || !mx) return std::nullopt;
        bounds = ColBounds{*mn, *mx, sph->first, sph->second};
    } else {
        auto mn = r.vector();
        auto mx = r.vector();
        auto sph = r.sphere(false);
        if (!mn || !mx || !sph) return std::nullopt;
        bounds = ColBounds{*mn, *mx, sph->first, sph->second};
    }

    std::vector<ColSphere> spheres;
    std::vector<ColBox> boxes;
    std::vector<Vec3> vertices;
    std::vector<ColFace> faces;

    if (old) {
        auto ns = r.u32();
        if (!ns) return std::nullopt;
        auto sph_vec = r.spheres(*ns, true);
        if (!sph_vec) return std::nullopt;
        spheres = std::move(*sph_vec);

        auto unknown_count = r.u32();
        if (!unknown_count || *unknown_count != 0) return std::nullopt;

        auto nb = r.u32();
        if (!nb) return std::nullopt;
        auto box_vec = r.boxes(*nb);
        if (!box_vec) return std::nullopt;
        boxes = std::move(*box_vec);

        auto nv = r.u32();
        if (!nv) return std::nullopt;
        auto raw_v = r.bytes(*nv * 12);
        if (!raw_v) return std::nullopt;
        Reader vr(*raw_v);
        vertices.reserve(*nv);
        for (size_t i = 0; i < *nv; ++i) {
            auto v = vr.vector();
            if (!v) return std::nullopt;
            vertices.push_back(*v);
        }

        auto nf = r.u32();
        if (!nf) return std::nullopt;
        auto raw_f = r.bytes(*nf * 16);
        if (!raw_f) return std::nullopt;
        Reader fr(*raw_f);
        faces.reserve(*nf);
        for (size_t i = 0; i < *nf; ++i) {
            auto i0 = fr.u32();
            auto i1 = fr.u32();
            auto i2 = fr.u32();
            auto surf = fr.surface();
            if (!i0 || !i1 || !i2 || !surf) return std::nullopt;
            faces.push_back(ColFace{{*i0, *i1, *i2}, *surf});
        }
    } else {
        auto ns = r.u16();
        auto nb = r.u16();
        auto nf = r.u16();
        if (!ns || !nb || !nf) return std::nullopt;
        if (!r.bytes(6)) return std::nullopt;

        auto so = r.u32();
        auto bo = r.u32();
        r.u32();
        auto vo = r.u32();
        auto fo = r.u32();
        r.u32();
        if (!so || !bo || !vo || !fo) return std::nullopt;

        if (version >= 3 && !r.bytes(12)) return std::nullopt;
        if (version == 4 && !r.bytes(4)) return std::nullopt;

        size_t header = r.position();

        auto sph_sec = section(data, *so, *ns, 20, header);
        if (!sph_sec) return std::nullopt;
        auto sph_vec = sph_sec->spheres(*ns, false);
        if (!sph_vec) return std::nullopt;
        spheres = std::move(*sph_vec);

        auto box_sec = section(data, *bo, *nb, 28, header);
        if (!box_sec) return std::nullopt;
        auto box_vec = box_sec->boxes(*nb);
        if (!box_vec) return std::nullopt;
        boxes = std::move(*box_vec);

        auto face_sec = section(data, *fo, *nf, 8, header);
        if (!face_sec) return std::nullopt;
        faces.reserve(*nf);
        uint32_t max_vert = 0;
        bool has_faces = (*nf > 0);

        for (size_t i = 0; i < *nf; ++i) {
            auto i0 = face_sec->u16();
            auto i1 = face_sec->u16();
            auto i2 = face_sec->u16();
            auto mat = face_sec->u8();
            auto lit = face_sec->u8();
            if (!i0 || !i1 || !i2 || !mat || !lit) return std::nullopt;
            faces.push_back(ColFace{{*i0, *i1, *i2}, Surface{*mat, 0, 0, *lit}});
            max_vert = std::max({max_vert, static_cast<uint32_t>(*i0), static_cast<uint32_t>(*i1), static_cast<uint32_t>(*i2)});
        }

        size_t nv = has_faces ? static_cast<size_t>(max_vert + 1) : 0;
        auto vert_sec = section(data, *vo, nv, 6, header);
        if (!vert_sec) return std::nullopt;
        vertices.reserve(nv);
        for (size_t i = 0; i < nv; ++i) {
            auto rx = vert_sec->u16();
            auto ry = vert_sec->u16();
            auto rz = vert_sec->u16();
            if (!rx || !ry || !rz) return std::nullopt;
            vertices.push_back(Vec3{
                static_cast<int16_t>(*rx) / 128.0f,
                static_cast<int16_t>(*ry) / 128.0f,
                static_cast<int16_t>(*rz) / 128.0f
            });
        }
    }

    for (const auto& f : faces) {
        if (f.indices[0] >= vertices.size() ||
            f.indices[1] >= vertices.size() ||
            f.indices[2] >= vertices.size()) {
            return std::nullopt;
        }
    }

    return ColModel{
        std::move(name),
        *model_id,
        bounds,
        std::move(spheres),
        std::move(boxes),
        std::move(vertices),
        std::move(faces)
    };
}

}

std::vector<ColModel> parse_col(std::span<const uint8_t> data) {
    std::vector<ColModel> out;
    size_t pos = 0;

    while (pos + 8 <= data.size()) {
        const uint8_t* p = data.data() + pos;
        uint8_t version = 0;
        if (std::memcmp(p, "COLL", 4) == 0) version = 1;
        else if (std::memcmp(p, "COL2", 4) == 0) version = 2;
        else if (std::memcmp(p, "COL3", 4) == 0) version = 3;
        else if (std::memcmp(p, "COL4", 4) == 0) version = 4;
        else {
            pos += 1;
            continue;
        }

        uint32_t size = static_cast<uint32_t>(p[4] | (p[5] << 8) | (p[6] << 16) | (p[7] << 24));
        size_t end = pos + 8 + size;

        if (end <= data.size()) {
            if (auto m = parse_model(data.subspan(pos, 8 + size), version)) {
                out.push_back(std::move(*m));
            }
            pos = end;
        } else {
            pos += 1;
        }
    }

    return out;
}

}
