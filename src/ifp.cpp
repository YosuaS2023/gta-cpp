#include "sa/ifp.hpp"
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
    size_t remaining() const { return pos < data.size() ? data.size() - pos : 0; }
    void set_data(std::span<const uint8_t> d) { data = d; }

    std::optional<std::span<const uint8_t>> bytes(size_t n) {
        if (pos + n > data.size()) return std::nullopt;
        auto slice = data.subspan(pos, n);
        pos += n;
        return slice;
    }

    std::optional<uint32_t> u32() {
        auto b = bytes(4);
        if (!b) return std::nullopt;
        return static_cast<uint32_t>((*b)[0] | ((*b)[1] << 8) | ((*b)[2] << 16) | ((*b)[3] << 24));
    }

    std::optional<int16_t> i16() {
        auto b = bytes(2);
        if (!b) return std::nullopt;
        return static_cast<int16_t>((*b)[0] | ((*b)[1] << 8));
    }

    std::optional<std::string> name() {
        auto b = bytes(24);
        if (!b) return std::nullopt;
        size_t len = 0;
        while (len < 24 && (*b)[len] != 0) ++len;
        return std::string(reinterpret_cast<const char*>(b->data()), len);
    }

    std::optional<size_t> count(size_t minimum) {
        auto val = u32();
        if (!val) return std::nullopt;
        size_t n = static_cast<size_t>(*val);
        if (minimum > 0 && n > remaining() / minimum) return std::nullopt;
        return n;
    }
};

static std::optional<Vec4> normalize_quat(Vec4 q) {
    if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
        return std::nullopt;
    }
    double sq = static_cast<double>(q.x) * q.x +
                static_cast<double>(q.y) * q.y +
                static_cast<double>(q.z) * q.z +
                static_cast<double>(q.w) * q.w;
    double norm = std::sqrt(sq);
    if (norm < 1e-12) return std::nullopt;
    float inv = static_cast<float>(1.0 / norm);
    return Vec4{q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

static std::optional<std::span<const uint8_t>> chunk(Reader& r, const char* id) {
    auto tag = r.bytes(4);
    if (!tag || std::memcmp(tag->data(), id, 4) != 0) return std::nullopt;
    auto len = r.u32();
    if (!len) return std::nullopt;
    auto b = r.bytes(*len);
    if (!b) return std::nullopt;
    size_t pad = (4 - (*len % 4)) % 4;
    if (pad > 0 && !r.bytes(pad)) return std::nullopt;
    return b;
}

static std::string c_string(std::span<const uint8_t> d) {
    size_t len = 0;
    while (len < d.size() && d[len] != 0) ++len;
    return std::string(reinterpret_cast<const char*>(d.data()), len);
}

static std::optional<float> get_f32(std::span<const uint8_t> d, size_t o) {
    if (o + 4 > d.size()) return std::nullopt;
    float v;
    std::memcpy(&v, d.data() + o, 4);
    if (!std::isfinite(v)) return std::nullopt;
    return v;
}

static std::optional<IfpPackage> parse_anpk(std::span<const uint8_t> data) {
    if (data.size() < 8) return std::nullopt;
    Reader header(data, 4);
    auto sz = header.u32();
    if (!sz) return std::nullopt;
    size_t body_end = 8 + static_cast<size_t>(*sz);
    if (body_end > data.size()) return std::nullopt;

    Reader r(data.subspan(8, *sz));
    auto info = chunk(r, "INFO");
    if (!info) return std::nullopt;

    Reader ir(*info);
    auto num_anims = ir.u32();
    if (!num_anims) return std::nullopt;
    if (static_cast<size_t>(*num_anims) > info->size() / 16) return std::nullopt;

    std::string pkg_name = (info->size() > 4) ? c_string(info->subspan(4)) : "anpk";
    std::vector<Animation> animations;
    animations.reserve(*num_anims);

    for (size_t i = 0; i < *num_anims; ++i) {
        auto name_chunk = chunk(r, "NAME");
        auto dgan_chunk = chunk(r, "DGAN");
        if (!name_chunk || !dgan_chunk) return std::nullopt;

        std::string anim_name = c_string(*name_chunk);
        Reader ar(*dgan_chunk);
        auto dgan_info = chunk(ar, "INFO");
        if (!dgan_info) return std::nullopt;

        Reader dir(*dgan_info);
        auto num_bones = dir.u32();
        if (!num_bones) return std::nullopt;

        std::vector<BoneTrack> bones;
        bones.reserve(*num_bones);

        for (size_t j = 0; j < *num_bones; ++j) {
            auto cpan = chunk(ar, "CPAN");
            if (!cpan) return std::nullopt;
            Reader br(*cpan);
            auto meta = chunk(br, "ANIM");
            if (!meta || meta->size() < 40) return std::nullopt;

            std::string bone_name = c_string(meta->subspan(0, 24));
            uint32_t nf = static_cast<uint32_t>((*meta)[28] | ((*meta)[29] << 8) | ((*meta)[30] << 16) | ((*meta)[31] << 24));
            uint32_t bone_id = 0xFFFFFFFF;
            if (meta->size() >= 44) {
                bone_id = static_cast<uint32_t>((*meta)[40] | ((*meta)[41] << 8) | ((*meta)[42] << 16) | ((*meta)[43] << 24));
            }

            auto kind_bytes = br.bytes(4);
            auto raw_size = br.u32();
            if (!kind_bytes || !raw_size) return std::nullopt;

            size_t stride = 0;
            if (std::memcmp(kind_bytes->data(), "KR00", 4) == 0) stride = 20;
            else if (std::memcmp(kind_bytes->data(), "KRT0", 4) == 0) stride = 32;
            else return std::nullopt;

            auto raw = br.bytes(*raw_size);
            if (!raw || nf * stride != raw->size()) return std::nullopt;

            std::vector<Keyframe> keyframes;
            keyframes.reserve(nf);

            for (size_t f = 0; f < nf; ++f) {
                size_t o = f * stride;
                bool sentinel = false;
                for (size_t check = 0; check < stride; check += 4) {
                    uint32_t val;
                    std::memcpy(&val, raw->data() + o + check, 4);
                    if (val == 0xFFFFFFFF) {
                        sentinel = true;
                        break;
                    }
                }
                if (sentinel) continue;

                auto r0 = get_f32(*raw, o + 0);
                auto r1 = get_f32(*raw, o + 4);
                auto r2 = get_f32(*raw, o + 8);
                auto r3 = get_f32(*raw, o + 12);
                if (!r0 || !r1 || !r2 || !r3) return std::nullopt;

                Vec4 rotation{-*r0, -*r1, -*r2, *r3};
                std::optional<Vec3> translation;
                if (stride == 32) {
                    auto t0 = get_f32(*raw, o + 16);
                    auto t1 = get_f32(*raw, o + 20);
                    auto t2 = get_f32(*raw, o + 24);
                    if (!t0 || !t1 || !t2) return std::nullopt;
                    translation = Vec3{*t0, *t1, *t2};
                }

                auto time_val = get_f32(*raw, o + stride - 4);
                if (!time_val || *time_val < 0.0f) return std::nullopt;

                keyframes.push_back(Keyframe{*time_val, rotation, translation});
            }

            std::sort(keyframes.begin(), keyframes.end(), [](const Keyframe& a, const Keyframe& b) {
                return a.time < b.time;
            });

            bones.push_back(BoneTrack{std::move(bone_name), bone_id, std::move(keyframes)});
        }

        animations.push_back(Animation{std::move(anim_name), std::move(bones)});
    }

    return IfpPackage{std::move(pkg_name), std::move(animations)};
}

}

std::optional<Vec4> slerp(Vec4 a, Vec4 b, float t) {
    auto na = normalize_quat(a);
    auto nb = normalize_quat(b);
    if (!na || !nb) return std::nullopt;

    float dot = na->x * nb->x + na->y * nb->y + na->z * nb->z + na->w * nb->w;
    if (dot < 0.0f) {
        nb->x = -nb->x;
        nb->y = -nb->y;
        nb->z = -nb->z;
        nb->w = -nb->w;
        dot = -dot;
    }
    dot = std::clamp(dot, 0.0f, 1.0f);

    float wa, wb;
    if (dot > 0.9995f) {
        wa = 1.0f - t;
        wb = t;
    } else {
        float angle = std::acos(dot);
        float sin_angle = std::sin(angle);
        wa = std::sin((1.0f - t) * angle) / sin_angle;
        wb = std::sin(t * angle) / sin_angle;
    }

    return normalize_quat(Vec4{
        wa * na->x + wb * nb->x,
        wa * na->y + wb * nb->y,
        wa * na->z + wb * nb->z,
        wa * na->w + wb * nb->w
    });
}

std::optional<Keyframe> sample_bone(const BoneTrack& bone, float t) {
    if (!std::isfinite(t) || bone.keyframes.empty()) return std::nullopt;

    const auto& keys = bone.keyframes;
    float t_min = keys.front().time;
    float t_max = keys.back().time;

    for (size_t i = 0; i < keys.size(); ++i) {
        if (!std::isfinite(keys[i].time) || !normalize_quat(keys[i].rotation)) return std::nullopt;
        if (keys[i].translation.has_value()) {
            const auto& tr = *keys[i].translation;
            if (!std::isfinite(tr.x) || !std::isfinite(tr.y) || !std::isfinite(tr.z)) return std::nullopt;
        }
        if (i > 0 && keys[i - 1].time > keys[i].time) return std::nullopt;
    }

    float clamped_t = std::clamp(t, t_min, t_max);

    auto it = std::upper_bound(keys.begin(), keys.end(), clamped_t, [](float val, const Keyframe& k) {
        return val < k.time;
    });

    if (it == keys.begin()) {
        auto norm = normalize_quat(keys.front().rotation);
        if (!norm) return std::nullopt;
        return Keyframe{clamped_t, *norm, keys.front().translation};
    }

    size_t idx_b = std::distance(keys.begin(), it);
    size_t idx_a = idx_b - 1;

    if (idx_b >= keys.size() || keys[idx_a].time == clamped_t) {
        auto norm = normalize_quat(keys[idx_a].rotation);
        if (!norm) return std::nullopt;
        return Keyframe{clamped_t, *norm, keys[idx_a].translation};
    }

    const auto& ka = keys[idx_a];
    const auto& kb = keys[idx_b];
    float alpha = (clamped_t - ka.time) / (kb.time - ka.time);

    auto rot = slerp(ka.rotation, kb.rotation, alpha);
    if (!rot) return std::nullopt;

    std::optional<Vec3> trans;
    if (ka.translation.has_value() && kb.translation.has_value()) {
        trans = Vec3{
            (1.0f - alpha) * ka.translation->x + alpha * kb.translation->x,
            (1.0f - alpha) * ka.translation->y + alpha * kb.translation->y,
            (1.0f - alpha) * ka.translation->z + alpha * kb.translation->z
        };
    }

    return Keyframe{clamped_t, *rot, trans};
}

std::optional<IfpPackage> parse_ifp(std::span<const uint8_t> data) {
    if (data.size() < 4) return std::nullopt;

    if (std::memcmp(data.data(), "ANPK", 4) == 0) {
        return parse_anpk(data);
    }
    if (std::memcmp(data.data(), "ANP3", 4) != 0) {
        return std::nullopt;
    }

    Reader r(data, 4);
    auto size_val = r.u32();
    if (!size_val) return std::nullopt;

    size_t total_size = static_cast<size_t>(*size_val) + 8;
    if (total_size > data.size()) return std::nullopt;
    r.set_data(data.subspan(0, total_size));

    auto pkg_name = r.name();
    auto num_anims = r.count(36);
    if (!pkg_name || !num_anims) return std::nullopt;

    std::vector<Animation> animations;
    animations.reserve(*num_anims);

    for (size_t a_idx = 0; a_idx < *num_anims; ++a_idx) {
        auto anim_name = r.name();
        auto num_bones = r.count(36);
        auto frame_bytes = r.u32();
        r.u32();
        if (!anim_name || !num_bones || !frame_bytes) return std::nullopt;

        size_t actual_bytes = 0;
        std::vector<BoneTrack> bones;
        bones.reserve(*num_bones);

        for (size_t b_idx = 0; b_idx < *num_bones; ++b_idx) {
            auto bone_name = r.name();
            auto kind = r.u32();
            if (!bone_name || !kind) return std::nullopt;

            size_t stride = 0;
            if (*kind == 3) stride = 10;
            else if (*kind == 4) stride = 16;
            else return std::nullopt;

            auto nf = r.count(stride);
            auto bone_id = r.u32();
            if (!nf || !bone_id) return std::nullopt;

            size_t bytes_len = *nf * stride;
            actual_bytes += bytes_len;

            auto raw = r.bytes(bytes_len);
            if (!raw) return std::nullopt;

            Reader fr(*raw);
            std::vector<Keyframe> keyframes;
            keyframes.reserve(*nf);
            float prev_time = 0.0f;

            for (size_t f = 0; f < *nf; ++f) {
                auto rx = fr.i16();
                auto ry = fr.i16();
                auto rz = fr.i16();
                auto rw = fr.i16();
                auto t_val = fr.i16();
                if (!rx || !ry || !rz || !rw || !t_val) return std::nullopt;

                float cur_time = static_cast<float>(*t_val) / 60.0f;
                if (cur_time < prev_time) return std::nullopt;
                prev_time = cur_time;

                Vec4 rotation{
                    static_cast<float>(*rx) / 4096.0f,
                    static_cast<float>(*ry) / 4096.0f,
                    static_cast<float>(*rz) / 4096.0f,
                    static_cast<float>(*rw) / 4096.0f
                };

                std::optional<Vec3> translation;
                if (*kind == 4) {
                    auto tx = fr.i16();
                    auto ty = fr.i16();
                    auto tz = fr.i16();
                    if (!tx || !ty || !tz) return std::nullopt;
                    translation = Vec3{
                        static_cast<float>(*tx) / 1024.0f,
                        static_cast<float>(*ty) / 1024.0f,
                        static_cast<float>(*tz) / 1024.0f
                    };
                }

                keyframes.push_back(Keyframe{cur_time, rotation, translation});
            }

            bones.push_back(BoneTrack{std::move(*bone_name), *bone_id, std::move(keyframes)});
        }

        if (actual_bytes != *frame_bytes) return std::nullopt;
        animations.push_back(Animation{std::move(*anim_name), std::move(bones)});
    }

    if (r.position() != total_size) return std::nullopt;
    return IfpPackage{std::move(*pkg_name), std::move(animations)};
}

}
