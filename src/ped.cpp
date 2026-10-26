#include "sa/ped.hpp"
#include <cmath>
#include <algorithm>
#include <cstring>

namespace sa {

namespace {


static Vec3 point_transform(const Mat4& m, Vec3 p) {
    return Vec3{
        m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12],
        m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13],
        m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]
    };
}

static Mat4 quat_to_matrix(Vec4 q, Vec3 t) {
    float x = q.x, y = q.y, z = q.z, w = q.w;
    Mat4 m = Mat4::identity();
    m.m[0]  = 1.0f - 2.0f * (y * y + z * z);
    m.m[1]  = 2.0f * (x * y + z * w);
    m.m[2]  = 2.0f * (x * z - y * w);
    m.m[3]  = 0.0f;

    m.m[4]  = 2.0f * (x * y - z * w);
    m.m[5]  = 1.0f - 2.0f * (x * x + z * z);
    m.m[6]  = 2.0f * (y * z + x * w);
    m.m[7]  = 0.0f;

    m.m[8]  = 2.0f * (x * z + y * w);
    m.m[9]  = 2.0f * (y * z - x * w);
    m.m[10] = 1.0f - 2.0f * (x * x + y * y);
    m.m[11] = 0.0f;

    m.m[12] = t.x;
    m.m[13] = t.y;
    m.m[14] = t.z;
    m.m[15] = 1.0f;
    return m;
}

static std::optional<Mat4> mat_inverse(const Mat4& in) {
    double a[4][8];
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            a[i][j] = static_cast<double>(in.m[j * 4 + i]);
            a[i][j + 4] = (i == j) ? 1.0 : 0.0;
        }
    }
    for (int k = 0; k < 4; ++k) {
        int pivot = k;
        double max_val = std::abs(a[k][k]);
        for (int i = k + 1; i < 4; ++i) {
            double v = std::abs(a[i][k]);
            if (v > max_val) {
                max_val = v;
                pivot = i;
            }
        }
        if (max_val < 1e-12) return std::nullopt;
        if (pivot != k) {
            for (int j = 0; j < 8; ++j) std::swap(a[k][j], a[pivot][j]);
        }
        double f = a[k][k];
        for (int j = 0; j < 8; ++j) a[k][j] /= f;
        for (int i = 0; i < 4; ++i) {
            if (i != k) {
                double factor = a[i][k];
                for (int j = 0; j < 8; ++j) a[i][j] -= factor * a[k][j];
            }
        }
    }
    Mat4 out;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            float val = static_cast<float>(a[i][j + 4]);
            if (!std::isfinite(val)) return std::nullopt;
            out.m[j * 4 + i] = val;
        }
    }
    return out;
}

static std::string trim_name(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) ++start;
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) --end;
    return std::string(sv.substr(start, end - start));
}

static bool str_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static std::optional<std::pair<std::vector<PedFrame>, std::vector<SkeletonBone>>> parse_skeleton(const RwChunk& frame_list_chunk) {
    auto parts = frame_list_chunk.children();
    auto struct_it = std::find_if(parts.begin(), parts.end(), [](const RwChunk& c) { return c.ty == RW_STRUCT; });
    if (struct_it == parts.end()) return std::nullopt;

    ByteReader r(struct_it->data);
    auto num_frames = r.u32();
    if (!num_frames || *num_frames == 0) return std::nullopt;
    size_t n = static_cast<size_t>(*num_frames);
    if (n > (struct_it->data.size() - 4) / 56) return std::nullopt;

    std::vector<PedFrame> frames;
    frames.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        Mat4 m = Mat4::identity();
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 3; ++row) {
                auto val = r.f32();
                if (!val || !std::isfinite(*val)) return std::nullopt;
                m.m[col * 4 + row] = *val;
            }
        }
        auto p_val = r.u32();
        r.u32();
        if (!p_val) return std::nullopt;
        int32_t p = static_cast<int32_t>(*p_val);
        std::optional<size_t> parent;
        if (p >= 0 && static_cast<size_t>(p) < i) parent = static_cast<size_t>(p);
        else if (p != -1) return std::nullopt;

        frames.push_back(PedFrame{"", std::nullopt, parent, m});
    }

    std::vector<RwChunk> exts;
    for (const auto& c : parts) {
        if (c.ty == RW_EXTENSION) exts.push_back(c);
    }
    if (exts.size() != n) return std::nullopt;

    struct TableNode {
        uint32_t id;
        size_t index;
        uint32_t flags;
    };
    std::optional<std::vector<TableNode>> table;

    for (size_t i = 0; i < n; ++i) {
        for (const auto& p : exts[i].children()) {
            if (p.ty == RW_NODE_NAME) {
                frames[i].name = p.string();
            }
            if (p.ty == RW_HANIM) {
                ByteReader hr(p.data);
                auto magic = hr.u32();
                if (!magic || *magic != 0x100) return std::nullopt;
                auto bone_id = hr.u32();
                auto count = hr.u32();
                if (!bone_id || !count) return std::nullopt;
                frames[i].bone_id = *bone_id;
                if (*count == 0) continue;
                if (table.has_value() || *count > 255) return std::nullopt;

                auto flags = hr.u32();
                hr.u32();
                if (!flags || (*flags & (1 | 2 | 16384)) != 0) return std::nullopt;

                if (!hr.skip(static_cast<size_t>(*count) * 12)) return std::nullopt;
                hr.o = 20;

                std::vector<TableNode> nodes;
                nodes.reserve(*count);
                for (size_t k = 0; k < *count; ++k) {
                    auto nid = hr.u32();
                    auto nidx = hr.u32();
                    auto nflg = hr.u32();
                    if (!nid || !nidx || !nflg) return std::nullopt;
                    nodes.push_back(TableNode{*nid, static_cast<size_t>(*nidx), *nflg});
                }
                table = std::move(nodes);
            }
        }
    }

    if (!table.has_value()) return std::nullopt;
    std::vector<std::optional<SkeletonBone>> bones(table->size());
    std::unordered_map<uint32_t, size_t> ids;

    for (size_t i = 0; i < frames.size(); ++i) {
        if (frames[i].bone_id.has_value()) {
            if (!ids.emplace(*frames[i].bone_id, i).second) return std::nullopt;
        }
    }

    std::vector<std::optional<size_t>> stack;
    std::optional<size_t> parent;

    for (const auto& node : *table) {
        if (node.index >= bones.size() || bones[node.index].has_value()) return std::nullopt;
        auto it = ids.find(node.id);
        if (it == ids.end()) return std::nullopt;
        size_t frame_index = it->second;

        if (node.flags & 2) {
            stack.push_back(parent);
        }
        bones[node.index] = SkeletonBone{node.id, frames[frame_index].name, frame_index, parent, node.flags};
        parent = node.index;
        if (node.flags & 1) {
            if (!stack.empty()) {
                parent = stack.back();
                stack.pop_back();
            } else {
                parent = std::nullopt;
            }
        }
    }

    std::vector<SkeletonBone> result_bones;
    result_bones.reserve(bones.size());
    for (auto& b : bones) {
        if (!b.has_value()) return std::nullopt;
        result_bones.push_back(std::move(*b));
    }

    for (const auto& b : result_bones) {
        auto p = frames[b.frame_index].parent;
        std::optional<size_t> expected;
        while (p.has_value()) {
            for (size_t j = 0; j < result_bones.size(); ++j) {
                if (result_bones[j].frame_index == *p) {
                    expected = j;
                    break;
                }
            }
            if (expected.has_value()) break;
            p = frames[*p].parent;
        }
        if (b.parent != expected) return std::nullopt;
    }

    return std::make_pair(std::move(frames), std::move(result_bones));
}

static std::optional<Skin> parse_skin(const RwChunk& sc, size_t nv, const std::vector<SkeletonBone>& bones, uint32_t dff_ver) {
    ByteReader r(sc.data);
    auto nb = r.u8();
    auto nu = r.u8();
    auto max_w = r.u8();
    r.u8();
    if (!nb || !nu || !max_w) return std::nullopt;
    if (*nb != bones.size() || *nu > *nb || *max_w > 4) return std::nullopt;

    auto used_bytes = r.bytes(*nu);
    if (!used_bytes) return std::nullopt;
    std::vector<uint8_t> used_bones(used_bytes->begin(), used_bytes->end());
    for (uint8_t b : used_bones) {
        if (b >= *nb) return std::nullopt;
    }

    auto idx_bytes = r.bytes(nv * 4);
    if (!idx_bytes) return std::nullopt;
    std::vector<std::array<uint8_t, 4>> indices;
    indices.reserve(nv);
    for (size_t i = 0; i < nv; ++i) {
        indices.push_back({(*idx_bytes)[i * 4 + 0], (*idx_bytes)[i * 4 + 1], (*idx_bytes)[i * 4 + 2], (*idx_bytes)[i * 4 + 3]});
    }

    auto weight_bytes = r.bytes(nv * 16);
    if (!weight_bytes) return std::nullopt;
    ByteReader wr(*weight_bytes);
    std::vector<std::array<float, 4>> weights;
    weights.reserve(nv);

    for (size_t i = 0; i < nv; ++i) {
        auto w0 = wr.f32();
        auto w1 = wr.f32();
        auto w2 = wr.f32();
        auto w3 = wr.f32();
        if (!w0 || !w1 || !w2 || !w3) return std::nullopt;
        std::array<float, 4> w = {*w0, *w1, *w2, *w3};
        double sum = 0.0;
        for (int k = 0; k < 4; ++k) {
            if (!std::isfinite(w[k]) || w[k] < 0.0f) return std::nullopt;
            sum += w[k];
        }
        if (sum <= 0.0) return std::nullopt;
        for (int k = 0; k < 4; ++k) {
            if (w[k] > 0.0f && indices[i][k] >= *nb) return std::nullopt;
            w[k] = static_cast<float>(w[k] / sum);
        }
        weights.push_back(w);
    }

    std::vector<Mat4> inverse_bind;
    std::vector<Mat4> bind;
    inverse_bind.reserve(*nb);
    bind.reserve(*nb);

    for (size_t i = 0; i < *nb; ++i) {
        if (dff_ver < 0x37000 && *max_w == 0) r.u32();
        Mat4 m = Mat4::identity();
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                auto val = r.f32();
                if (!val || !std::isfinite(*val)) return std::nullopt;
                if (row < 3) m.m[col * 4 + row] = *val;
            }
        }
        auto inv = mat_inverse(m);
        if (!inv) return std::nullopt;
        bind.push_back(*inv);
        inverse_bind.push_back(m);
    }

    std::vector<Mat4> bind_local;
    bind_local.reserve(bones.size());
    for (size_t i = 0; i < bones.size(); ++i) {
        if (bones[i].parent.has_value()) {
            bind_local.push_back(mat_mul(inverse_bind[*bones[i].parent], bind[i]));
        } else {
            bind_local.push_back(bind[i]);
        }
    }

    return Skin{std::move(used_bones), std::move(indices), std::move(weights), std::move(inverse_bind), std::move(bind_local)};
}

}

std::optional<Ped> Ped::load(std::span<const uint8_t> dff_data) {
    auto root = chunk_at(dff_data, 0);
    if (!root || root->first.ty != RW_CLUMP) return std::nullopt;

    auto frame_list_c = root->first.child(RW_FRAMELIST);
    if (!frame_list_c) return std::nullopt;

    auto skel = parse_skeleton(*frame_list_c);
    if (!skel) return std::nullopt;
    auto [frames, bones] = std::move(*skel);

    auto geom_list_c = root->first.child(RW_GEOMLIST);
    if (!geom_list_c) return std::nullopt;

    auto struct_c = geom_list_c->child(RW_STRUCT);
    if (!struct_c) return std::nullopt;
    ByteReader sr(struct_c->data);
    auto count_val = sr.u32();
    if (!count_val || *count_val == 0) return std::nullopt;

    std::vector<Geometry> geometries;
    std::vector<Skin> skins;

    for (const auto& g_chunk : geom_list_c->children()) {
        if (g_chunk.ty != RW_GEOMETRY) continue;
        auto geom = parse_geometry(g_chunk);
        if (!geom) return std::nullopt;

        auto ext_c = g_chunk.child(RW_EXTENSION);
        if (!ext_c) return std::nullopt;
        auto skin_c = ext_c->child(RW_SKIN);
        if (!skin_c) return std::nullopt;

        auto sk = parse_skin(*skin_c, geom->pos.size(), bones, g_chunk.ver);
        if (!sk) return std::nullopt;

        geometries.push_back(std::move(*geom));
        skins.push_back(std::move(*sk));
    }

    if (geometries.empty() || geometries.size() != static_cast<size_t>(*count_val)) {
        return std::nullopt;
    }

    std::unordered_map<std::string, uint32_t> frame_bone_ids;
    for (const auto& f : frames) {
        if (f.bone_id.has_value()) {
            frame_bone_ids[f.name] = *f.bone_id;
        }
    }

    std::vector<size_t> order(bones.size());
    for (size_t i = 0; i < bones.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return bones[a].frame_index < bones[b].frame_index;
    });

    return Ped{
        std::move(geometries),
        std::move(skins),
        std::move(bones),
        std::move(frames),
        std::move(frame_bone_ids),
        std::move(order)
    };
}

static Mat4 aim_joint(Mat4 m, const AimRotation& aim) {
    float s = std::sin(aim.yaw);
    float c = std::cos(aim.yaw);
    float sp = std::sin(aim.pitch);
    float cp = std::cos(aim.pitch);
    for (int col = 0; col < 3; ++col) {
        float x = m.m[col * 4 + 0] * c - m.m[col * 4 + 1] * s;
        float y = m.m[col * 4 + 0] * s + m.m[col * 4 + 1] * c;
        float z = m.m[col * 4 + 2];
        m.m[col * 4 + 0] = x;
        m.m[col * 4 + 1] = y * cp - z * sp;
        m.m[col * 4 + 2] = y * sp + z * cp;
    }
    return m;
}

std::vector<Vec3> Ped::bind_pose() const {
    return pose_aim(std::nullopt, std::nullopt, std::nullopt);
}

std::vector<Vec3> Ped::pose(const Animation& anim, float t) const {
    return pose_aim(std::make_pair(&anim, t), std::nullopt, std::nullopt);
}

std::vector<Vec3> Ped::pose_aim(
    std::optional<std::pair<const Animation*, float>> anim,
    std::optional<std::pair<const Animation*, float>> over,
    std::optional<AimRotation> aim
) const {
    std::vector<std::optional<Keyframe>> samples(bones.size());

    for (size_t i = 0; i < bones.size(); ++i) {
        const auto& bone = bones[i];
        if (bone.bone_id != 301 && bone.bone_id != 302 && over.has_value()) {
            const auto* over_anim = over->first;
            float to = over->second;
            const BoneTrack* tr = nullptr;
            for (const auto& b : over_anim->bones) {
                if (b.bone_id == bone.bone_id || str_iequals(trim_name(b.name), trim_name(bone.name))) {
                    tr = &b;
                    break;
                }
            }
            if (tr) {
                if (auto k = sample_bone(*tr, to)) {
                    samples[i] = k;
                    continue;
                }
            }
        }

        if (bone.bone_id == 301 || bone.bone_id == 302 || !anim.has_value()) continue;
        const auto* base_anim = anim->first;
        float tb = anim->second;
        const BoneTrack* tr = nullptr;
        for (const auto& b : base_anim->bones) {
            if (b.bone_id == bone.bone_id || str_iequals(trim_name(b.name), trim_name(bone.name))) {
                tr = &b;
                break;
            }
        }
        if (tr) {
            samples[i] = sample_bone(*tr, tb);
        }
    }

    std::vector<Vec3> out;

    for (size_t g_idx = 0; g_idx < geometries.size(); ++g_idx) {
        const auto& g = geometries[g_idx];
        const auto& s = skins[g_idx];

        std::vector<Mat4> world(bones.size(), Mat4::identity());

        for (size_t bone_idx : order) {
            Mat4 local = s.bind_local[bone_idx];
            if (samples[bone_idx].has_value()) {
                const auto& k = *samples[bone_idx];
                Vec3 pos = k.translation.value_or(Vec3{local.m[12], local.m[13], local.m[14]});
                local = quat_to_matrix(k.rotation, pos);
            }
            if (bones[bone_idx].parent.has_value()) {
                world[bone_idx] = mat_mul(world[*bones[bone_idx].parent], local);
            } else {
                world[bone_idx] = local;
            }
            if (aim.has_value() && aim->bone == bones[bone_idx].bone_id) {
                world[bone_idx] = aim_joint(world[bone_idx], *aim);
            }
        }

        std::vector<Mat4> palette(bones.size());
        for (size_t b = 0; b < bones.size(); ++b) {
            palette[b] = mat_mul(world[b], s.inverse_bind[b]);
        }

        for (size_t v_idx = 0; v_idx < g.pos.size(); ++v_idx) {
            Vec3 v{0.0f, 0.0f, 0.0f};
            Vec3 p = g.pos[v_idx];
            for (int k = 0; k < 4; ++k) {
                float w = s.weights[v_idx][k];
                if (w == 0.0f) continue;
                Vec3 q = point_transform(palette[s.indices[v_idx][k]], p);
                v.x += w * q.x;
                v.y += w * q.y;
                v.z += w * q.z;
            }
            if (std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z)) {
                out.push_back(v);
            } else {
                out.push_back(p);
            }
        }
    }

    return out;
}

std::optional<Mat4> Ped::bone_matrix(
    uint32_t id,
    std::optional<std::pair<const Animation*, float>> anim,
    std::optional<std::pair<const Animation*, float>> over,
    std::optional<AimRotation> aim
) const {
    if (skins.empty()) return std::nullopt;
    const auto& s = skins[0];

    auto it = std::find_if(bones.begin(), bones.end(), [&](const SkeletonBone& b) { return b.bone_id == id; });
    if (it == bones.end()) return std::nullopt;
    size_t target_idx = std::distance(bones.begin(), it);

    std::vector<Mat4> world(bones.size(), Mat4::identity());

    for (size_t bone_idx : order) {
        Mat4 local = s.bind_local[bone_idx];
        const auto& bone = bones[bone_idx];
        if (bone.bone_id != 301 && bone.bone_id != 302) {
            std::optional<Keyframe> sampled_key;
            if (over.has_value()) {
                const auto* o = over->first;
                float to = over->second;
                for (const auto& b : o->bones) {
                    if (b.bone_id == bone.bone_id || str_iequals(trim_name(b.name), trim_name(bone.name))) {
                        sampled_key = sample_bone(b, to);
                        break;
                    }
                }
            }
            if (!sampled_key.has_value() && anim.has_value()) {
                const auto* a = anim->first;
                float tb = anim->second;
                for (const auto& b : a->bones) {
                    if (b.bone_id == bone.bone_id || str_iequals(trim_name(b.name), trim_name(bone.name))) {
                        sampled_key = sample_bone(b, tb);
                        break;
                    }
                }
            }
            if (sampled_key.has_value()) {
                Vec3 pos = sampled_key->translation.value_or(Vec3{local.m[12], local.m[13], local.m[14]});
                local = quat_to_matrix(sampled_key->rotation, pos);
            }
        }
        if (bone.parent.has_value()) {
            world[bone_idx] = mat_mul(world[*bone.parent], local);
        } else {
            world[bone_idx] = local;
        }
        if (aim.has_value() && aim->bone == bone.bone_id) {
            world[bone_idx] = aim_joint(world[bone_idx], *aim);
        }
    }

    for (float val : world[target_idx].m) {
        if (!std::isfinite(val)) return std::nullopt;
    }
    return world[target_idx];
}

std::vector<Vec3> Ped::pose_layered(
    const Animation& base, float tb,
    const Animation& over, float to
) const {
    return pose_aim(std::make_pair(&base, tb), std::make_pair(&over, to), std::nullopt);
}

}
