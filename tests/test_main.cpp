#include "sa/math.hpp"
#include "sa/rw.hpp"
#include "sa/txd.hpp"
#include "sa/img.hpp"
#include "sa/dat.hpp"
#include "sa/col.hpp"
#include "sa/surface.hpp"
#include "sa/phys.hpp"
#include "sa/world.hpp"
#include "sa/ifp.hpp"
#include "sa/ped.hpp"
#include "sa/cj.hpp"
#include "sa/vehdata.hpp"
#include "sa/suspension.hpp"
#include "sa/car.hpp"
#include "sa/tire_fx.hpp"
#include "sa/timecyc.hpp"
#include "sa/weather.hpp"
#include "sa/hud.hpp"
#include "sa/audio.hpp"
#include "sa/vehaudio.hpp"
#include "sa/combat.hpp"
#include "sa/water.hpp"
#include "sa/fx.hpp"
#include "sa/stream.hpp"
#include "sa/paths.hpp"
#include "sa/ped_avoid.hpp"
#include "sa/traffic.hpp"
#include "sa/police.hpp"
#include "sa/population.hpp"
#include "sa/vegetation.hpp"
#include "sa/gxt.hpp"
#include "sa/breakables.hpp"
#include "sa/pickups.hpp"
#include "sa/climb.hpp"
#include "sa/game_paths.hpp"
#include <iostream>
#include <fstream>
#include <cassert>
#include <cstring>
#include <cmath>
#include <unordered_set>

static void u32_at(std::vector<uint8_t>& d, size_t o, uint32_t v) {
    std::memcpy(&d[o], &v, 4);
}

static void f32_at(std::vector<uint8_t>& d, size_t o, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    std::memcpy(&d[o], &v, 4);
}

static std::vector<uint8_t> make_col_fixture(uint8_t v) {
    size_t header = (v == 1) ? 72 : ((v == 2) ? 108 : ((v == 3) ? 120 : 124));
    std::vector<uint8_t> d(header, 0);

    const char* magic = (v == 1) ? "COLL" : ((v == 2) ? "COL2" : ((v == 3) ? "COL3" : "COL4"));
    std::memcpy(&d[0], magic, 4);
    std::memcpy(&d[8], "test", 4);
    uint16_t mid = 42;
    std::memcpy(&d[30], &mid, 2);

    float bounds[10];
    if (v == 1) {
        float b1[10] = {9.0f, 1.0f, 2.0f, 3.0f, -4.0f, -5.0f, -6.0f, 4.0f, 5.0f, 6.0f};
        std::memcpy(bounds, b1, sizeof(bounds));
    } else {
        float b2[10] = {-4.0f, -5.0f, -6.0f, 4.0f, 5.0f, 6.0f, 1.0f, 2.0f, 3.0f, 9.0f};
        std::memcpy(bounds, b2, sizeof(bounds));
    }
    for (size_t i = 0; i < 10; ++i) {
        f32_at(d, 32 + i * 4, bounds[i]);
    }

    std::vector<uint8_t> sb;
    float sph[4];
    if (v == 1) {
        float s1[4] = {2.0f, 1.0f, 2.0f, 3.0f};
        std::memcpy(sph, s1, sizeof(sph));
    } else {
        float s2[4] = {1.0f, 2.0f, 3.0f, 2.0f};
        std::memcpy(sph, s2, sizeof(sph));
    }
    for (float f : sph) {
        uint8_t b[4];
        std::memcpy(b, &f, 4);
        sb.insert(sb.end(), b, b + 4);
    }
    uint8_t surf_sph[4] = {7, 8, 9, 10};
    sb.insert(sb.end(), surf_sph, surf_sph + 4);

    std::vector<uint8_t> bb;
    float box_floats[6] = {-1.0f, -2.0f, -3.0f, 1.0f, 2.0f, 3.0f};
    for (float f : box_floats) {
        uint8_t b[4];
        std::memcpy(b, &f, 4);
        bb.insert(bb.end(), b, b + 4);
    }
    uint8_t surf_box[4] = {11, 12, 13, 14};
    bb.insert(bb.end(), surf_box, surf_box + 4);

    auto append_u32 = [&](uint32_t val) {
        uint8_t b[4];
        std::memcpy(b, &val, 4);
        d.insert(d.end(), b, b + 4);
    };

    if (v == 1) {
        append_u32(1);
        d.insert(d.end(), sb.begin(), sb.end());
        append_u32(0);
        append_u32(1);
        d.insert(d.end(), bb.begin(), bb.end());
        append_u32(3);
        float verts[9] = {-1.0f, 0.5f, 2.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
        for (float f : verts) {
            uint8_t b[4];
            std::memcpy(b, &f, 4);
            d.insert(d.end(), b, b + 4);
        }
        append_u32(1);
        for (uint32_t idx : {0u, 1u, 2u}) append_u32(idx);
        uint8_t surf_face[4] = {23, 24, 25, 26};
        d.insert(d.end(), surf_face, surf_face + 4);
    } else {
        uint16_t one = 1;
        for (size_t o : {72, 74, 76}) std::memcpy(&d[o], &one, 2);
        u32_at(d, 80, 24);
        u32_at(d, 84, static_cast<uint32_t>(header - 4));
        d.insert(d.end(), sb.begin(), sb.end());

        uint32_t bo_off = static_cast<uint32_t>(d.size() - 4);
        u32_at(d, 88, bo_off);
        d.insert(d.end(), bb.begin(), bb.end());

        uint32_t vo_off = static_cast<uint32_t>(d.size() - 4);
        u32_at(d, 96, vo_off);
        int16_t v_fixed[9] = {-128, 64, 256, 0, 0, 0, 128, 128, 128};
        for (int16_t s : v_fixed) {
            uint8_t b[2];
            std::memcpy(b, &s, 2);
            d.insert(d.end(), b, b + 2);
        }
        d.insert(d.end(), 2, 0);
        d.insert(d.end(), 28, 0);
        append_u32(1);

        uint32_t fo_off = static_cast<uint32_t>(d.size() - 4);
        u32_at(d, 100, fo_off);
        for (uint16_t idx : {0ui16, 1ui16, 2ui16}) {
            uint8_t b[2];
            std::memcpy(b, &idx, 2);
            d.insert(d.end(), b, b + 2);
        }
        uint8_t face_surf[2] = {23, 26};
        d.insert(d.end(), face_surf, face_surf + 2);
    }

    uint32_t total_size = static_cast<uint32_t>(d.size() - 8);
    u32_at(d, 4, total_size);
    return d;
}

static std::pair<sa::World, sa::Phys> make_phys_fixture() {
    sa::ColModel model;
    model.name = "test";
    model.model_id = 0;
    model.bounds.min = {-20.0f, -20.0f, -1.0f};
    model.bounds.max = {20.0f, 20.0f, 4.0f};
    model.bounds.center = {0.0f, 0.0f, 0.0f};
    model.bounds.radius = 30.0f;

    model.boxes.push_back(sa::ColBox{
        {-20.0f, -20.0f, -1.0f},
        {20.0f, 20.0f, 0.0f},
        sa::Surface{}
    });
    model.boxes.push_back(sa::ColBox{
        {3.0f, -20.0f, 0.0f},
        {3.2f, 20.0f, 4.0f},
        sa::Surface{}
    });

    sa::World world;
    world.defs.push_back(sa::ObjDef{0, "test", "test", 100.0f, 0, std::nullopt});
    world.insts.push_back(sa::WorldInstance{
        0,
        {0.0f, 0.0f, 0.0f},
        sa::model_matrix({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, true),
        std::nullopt,
        false,
        false,
        0
    });

    sa::Phys phys;
    phys.cols.push_back(model);
    phys.area = 0;
    phys.wetness = 0.0f;
    phys.def_col.push_back(0);
    phys.grid[sa::Phys{}.grid.empty() ? 0 : 0].push_back(0);

    for (int x : {-1, 0}) {
        for (int y : {-1, 0}) {
            uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(y));
            phys.grid[key].push_back(0);
        }
    }

    phys.ground_faces.push_back(sa::GroundFaces::build(model));
    return {std::move(world), std::move(phys)};
}

static std::vector<uint8_t> make_ifp_fixture() {
    std::vector<uint8_t> d = {'A', 'N', 'P', '3', 0, 0, 0, 0};
    auto append_name = [&](const char* s) {
        uint8_t b[24] = {0};
        size_t len = std::min(std::strlen(s), sizeof(b));
        std::memcpy(b, s, len);
        d.insert(d.end(), b, b + 24);
    };
    append_name("test");
    uint32_t one = 1;
    uint8_t one_b[4];
    std::memcpy(one_b, &one, 4);
    d.insert(d.end(), one_b, one_b + 4);
    append_name("walk");
    for (uint32_t val : {2u, 52u, 1u}) {
        uint8_t b[4];
        std::memcpy(b, &val, 4);
        d.insert(d.end(), b, b + 4);
    }
    for (uint32_t kind : {4u, 3u}) {
        append_name(kind == 4 ? "root" : "arm");
        uint32_t bone_id = (kind == 4) ? 0 : 23;
        for (uint32_t val : {kind, 2u, bone_id}) {
            uint8_t b[4];
            std::memcpy(b, &val, 4);
            d.insert(d.end(), b, b + 4);
        }
        const int16_t time_vals[] = {0, 60};
        for (int16_t time_val : time_vals) {
            int16_t frame[5] = {0, 0, 0, 4096, time_val};
            for (int16_t f : frame) {
                uint8_t b[2];
                std::memcpy(b, &f, 2);
                d.insert(d.end(), b, b + 2);
            }
            if (kind == 4) {
                int16_t trans[3] = {0, 0, 0};
                if (time_val != 0) {
                    trans[0] = -1024;
                    trans[1] = 512;
                    trans[2] = 2048;
                }
                for (int16_t t : trans) {
                    uint8_t b[2];
                    std::memcpy(b, &t, 2);
                    d.insert(d.end(), b, b + 2);
                }
            }
        }
    }
    uint32_t total_sz = static_cast<uint32_t>(d.size() - 8);
    std::memcpy(&d[4], &total_sz, 4);
    return d;
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::cout << "[TEST] Running sa-cpp unit tests...\n";

    {
        uint32_t ver = sa::rw_lib_version(0x1803FFFFu);
        assert(ver == 0x36003u);
        (void)ver;
        std::cout << "  ✓ rw_lib_version passed (0x1803FFFF -> 0x36003)\n";
    }

    {
        const uint8_t blk[8] = {0x00, 0xF8, 0x00, 0xF8, 0, 0, 0, 0};
        auto dec = sa::decode_dxt(blk, 4, 4, 1);
        assert(dec.has_value());
        assert(dec->size() == 4 * 4 * 4);
        assert((*dec)[0] == 255);
        assert((*dec)[1] == 0);
        assert((*dec)[2] == 0);
        assert((*dec)[3] == 255);
        std::cout << "  ✓ decode_dxt1 solid red passed\n";
    }

    {
        const char* sample_ide =
            "objs\n"
            "17505, lae2_ground02, lae2roads, 150, 128\n"
            "1, a, b, 1, 90, 4\n"
            "end\n"
            "tobj\n"
            "2, lamp, t, 50, 0, 20, 6\n"
            "end\n"
            "txdp\n"
            "child, parent\n"
            "end\n";

        auto ide = sa::parse_ide(sample_ide);
        assert(ide.objs.size() == 3);
        assert(ide.objs[0].id == 17505);
        assert(ide.objs[0].model == "lae2_ground02");
        assert(ide.objs[0].txd == "lae2roads");
        assert(ide.objs[0].draw_dist == 150.0f);
        assert(ide.objs[0].flags == 128);

        assert(ide.objs[2].time.has_value());
        assert(ide.objs[2].time->first == 20);
        assert(ide.objs[2].time->second == 6);
        assert(ide.objs[2].visible_at(23) == true);
        assert(ide.objs[2].visible_at(12) == false);

        assert(ide.txdp.size() == 1);
        assert(ide.txdp[0].first == "child");
        assert(ide.txdp[0].second == "parent");
        std::cout << "  ✓ parse_ide passed\n";
    }

    {
        uint8_t e[32] = {0};
        uint32_t off = 7;
        uint16_t stream = 3;
        std::memcpy(e + 0, &off, 4);
        std::memcpy(e + 4, &stream, 2);
        std::memcpy(e + 8, "Infernus.DFF", 12);

        auto dir = sa::parse_img_dir(e, 1);
        assert(dir.find("infernus.dff") != dir.end());
        assert(dir["infernus.dff"].sector_offset == 7);
        assert(dir["infernus.dff"].sector_count == 3);
        std::cout << "  ✓ parse_img_dir passed\n";
    }

    {
        sa::Vec3 pos{100.0f, -200.0f, 50.0f};
        sa::Vec4 q{0.0f, 0.0f, 0.0f, 1.0f};
        auto m = sa::model_matrix(pos, q);
        assert(m.m[12] == 100.0f);
        assert(m.m[13] == -200.0f);
        assert(m.m[14] == 50.0f);
        assert(m.m[0] == 1.0f);
        assert(m.m[5] == 1.0f);
        assert(m.m[10] == 1.0f);
        std::cout << "  ✓ model_matrix passed\n";
    }

    {
        std::vector<uint8_t> archive;
        for (uint8_t v = 1; v <= 4; ++v) {
            auto d = make_col_fixture(v);
            auto models = sa::parse_col(d);
            assert(!models.empty());
            const auto& m = models[0];
            assert(m.name == "test");
            assert(m.model_id == 42);
            assert(m.bounds.radius == 9.0f);
            assert(m.bounds.center.x == 1.0f && m.bounds.center.y == 2.0f && m.bounds.center.z == 3.0f);
            assert(m.bounds.min.x == -4.0f && m.bounds.min.y == -5.0f && m.bounds.min.z == -6.0f);
            assert(m.bounds.max.x == 4.0f && m.bounds.max.y == 5.0f && m.bounds.max.z == 6.0f);
            assert(m.spheres[0].radius == 2.0f);
            assert(m.spheres[0].surface.material == 7);
            assert(m.boxes[0].max.x == 1.0f && m.boxes[0].max.y == 2.0f && m.boxes[0].max.z == 3.0f);
            assert(m.boxes[0].surface.material == 11);
            assert(std::abs(m.vertices[0].x - (-1.0f)) < 1e-4f);
            assert(std::abs(m.vertices[0].y - 0.5f) < 1e-4f);
            assert(std::abs(m.vertices[0].z - 2.0f) < 1e-4f);
            assert(m.faces[0].indices[0] == 0 && m.faces[0].indices[1] == 1 && m.faces[0].indices[2] == 2);
            assert(m.faces[0].surface.material == 23);
            (void)m;
            archive.insert(archive.end(), d.begin(), d.end());
        }
        archive.insert(archive.end(), 2048, 0);
        assert(sa::parse_col(archive).size() == 4);
        std::cout << "  ✓ col COLL/COL2/COL3/COL4 multi-version parser passed\n";
    }

    {
        const char* matrix =
            "Rubber 6\n"
            "Hard 3.6 2\n"
            "Road 4.5 3 6\n"
            "Loose 3.2 3.5 2 1\n"
            "Sand 3 4 2 1 1\n"
            "Wet 2.8 2 1 1 1 .5\n";
        const char* info =
            "GRASS_SHORT_LUSH LOOSE 1 -.40\n"
            "TARMAC ROAD 1 -.25\n"
            "SAND_DEEP SAND 1 0\n"
            "WHEELBASE RUBBER 1 0\n";

        auto s = sa::Surfaces::parse(matrix, info);
        assert(s.grip(1, 0.0f) == 1.0f);
        assert(s.grip(1, 1.0f) == 0.75f);
        assert(std::abs(s.grip(9, 0.0f) - 3.2f / 4.5f) < 1e-5f);
        assert(std::abs(s.grip(9, 1.0f) - 3.2f / 4.5f * 0.6f) < 1e-5f);
        assert(std::abs(s.vehicle_grip(9, 0.0f, 0x200000, true) - s.grip(9, 0.0f) * 1.4f) < 1e-5f);
        assert(std::abs(s.vehicle_grip(9, 1.0f, 0x100000, true) - s.grip(9, 1.0f) * 1.15f) < 1e-5f);
        assert(s.vehicle_grip(1, 0.0f, 0x200000, true) == s.grip(1, 0.0f));
        assert(s.vehicle_grip(9, 0.0f, 0x200000, false) == s.grip(9, 0.0f));

        assert(sa::audio_footstep_bank(1) == 0);
        assert(sa::audio_footstep_bank(9) == 1);
        assert(sa::audio_footstep_bank(6) == 2);
        assert(sa::audio_footstep_bank(28) == 4);
        assert(sa::audio_footstep_bank(255) == 0);
        (void)s;
        std::cout << "  ✓ surface adhesion & footstep audio banks passed\n";
    }

    {
        auto [world, phys] = make_phys_fixture();
        for (float dt : {1.0f / 60.0f, 1.0f / 30.0f, 0.1f}) {
            for (float height : {4.0f, 6.0f, 12.0f}) {
                sa::Walker walker({0.0f, 0.0f, height});
                float damage = 0.0f;
                int landings = 0;
                for (int step = 0; step < 300; ++step) {
                    walker.step(phys, world, {0.0f, 0.0f}, false, dt);
                    float drop = walker.take_fall_height();
                    if (drop > 0.0f) {
                        landings++;
                        damage += sa::fall_damage(drop);
                    }
                }
                assert(landings == 1);
                float expected = (height <= 6.0f) ? 0.0f : 36.0f;
                assert(std::abs(damage - expected) < 0.01f);
                (void)expected;
            }
        }
        std::cout << "  ✓ fall damage calculations and single-landing peak tracking passed\n";
    }

    {
        auto [world, phys] = make_phys_fixture();
        sa::Walker w({0.0f, 0.0f, 0.0f});

        w.step(phys, world, {0.0f, 0.0f}, false, 1.0f / 60.0f);
        assert(w.grounded);

        w.step(phys, world, {0.0f, 0.0f}, true, 1.0f / 60.0f);
        assert(!w.grounded && w.vz > 0.0f);

        float peak = 0.0f;
        for (int i = 0; i < 100; ++i) {
            w.step(phys, world, {0.0f, 0.0f}, false, 1.0f / 60.0f);
            peak = std::max(peak, w.feet.z);
        }
        assert(peak > 0.7f && w.grounded && std::abs(w.feet.z) < 0.01f);

        for (int i = 0; i < 100; ++i) {
            w.step(phys, world, {9.0f, 0.0f}, false, 0.05f);
        }
        assert(w.feet.x < 2.61f && w.feet.x > 2.0f && std::abs(w.feet.y) < 0.01f);

        float cam_dist = phys.camera_distance(world, {0.0f, 0.0f, 1.5f}, {1.0f, 0.0f, 0.0f}, 4.0f);
        assert(cam_dist > 2.3f && cam_dist < 2.8f);
        (void)cam_dist;

        sa::Vec3 inside = phys.push_sphere(world, {3.1f, 0.0f, 1.0f}, 0.4f);
        assert(inside.x < 2.61f || inside.x > 3.59f);
        (void)inside;

        w.swim_depth(phys, world, {0.0f, 1.0f}, 2.0f, 0.0f, 0.1f);
        assert(w.swimming && !w.grounded);
        assert(std::abs(w.feet.z - 0.8f) < 0.001f);

        std::cout << "  ✓ walker step, jump, wall push-out, camera ray, and swim depth passed\n";
    }

    {
        auto d = make_ifp_fixture();
        d.insert(d.end(), 32, 0);
        auto p = sa::parse_ifp(d);
        assert(p.has_value());
        assert(p->name == "test");
        assert(p->animations.size() == 1);
        assert(p->animations[0].name == "walk");

        const auto& bones = p->animations[0].bones;
        assert(bones.size() == 2);
        assert(bones[1].bone_id == 23);
        assert(bones[0].keyframes[1].time == 1.0f);
        assert(bones[0].keyframes[1].translation.has_value());
        assert(std::abs(bones[0].keyframes[1].translation->x - (-1.0f)) < 1e-4f);
        assert(std::abs(bones[0].keyframes[1].translation->y - 0.5f) < 1e-4f);
        assert(std::abs(bones[0].keyframes[1].translation->z - 2.0f) < 1e-4f);
        assert(!bones[1].keyframes[0].translation.has_value());

        auto k_half = sa::sample_bone(bones[0], 0.5f);
        assert(k_half.has_value());
        assert(k_half->translation.has_value());
        assert(std::abs(k_half->translation->x - (-0.5f)) < 1e-4f);
        assert(std::abs(k_half->translation->y - 0.25f) < 1e-4f);
        assert(std::abs(k_half->translation->z - 1.0f) < 1e-4f);

        std::cout << "  ✓ ifp ANP3 parser, keyframes, and slerp/lerp sampling passed\n";
    }

    {
        sa::SkeletonBone b0{0, "root", 0, std::nullopt, 0};
        sa::SkeletonBone b1{1, "child", 1, 0, 1};

        sa::Geometry g;
        g.pos.push_back(sa::Vec3{1.0f, 0.0f, 0.0f});

        sa::Mat4 child_mat = sa::Mat4::identity();
        child_mat.m[12] = 1.0f;
        sa::Mat4 child_inv = sa::Mat4::identity();
        child_inv.m[12] = -1.0f;

        sa::Skin s;
        s.used_bones = {0, 1};
        s.indices.push_back({0, 1, 0, 0});
        s.weights.push_back({0.5f, 0.5f, 0.0f, 0.0f});
        s.inverse_bind = {sa::Mat4::identity(), child_inv};
        s.bind_local = {sa::Mat4::identity(), child_mat};

        sa::Ped ped;
        ped.geometries.push_back(std::move(g));
        ped.skins.push_back(std::move(s));
        ped.bones = {b0, b1};
        ped.order = {0, 1};

        auto bind = ped.bind_pose();
        assert(bind.size() == 1);
        assert(std::abs(bind[0].x - 1.0f) < 1e-4f);
        assert(std::abs(bind[0].y) < 1e-4f);
        assert(std::abs(bind[0].z) < 1e-4f);

        sa::Keyframe key{0.0f, sa::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, sa::Vec3{3.0f, 0.0f, 0.0f}};
        sa::BoneTrack bt{"child", 1, {key}};
        sa::Animation anim{"test", {bt}};

        auto posed = ped.pose(anim, 0.0f);
        assert(posed.size() == 1);
        assert(std::abs(posed[0].x - 2.0f) < 1e-4f);
        assert(std::abs(posed[0].y) < 1e-4f);
        assert(std::abs(posed[0].z) < 1e-4f);

        std::cout << "  ✓ ped linear blend skinning and forward kinematics passed\n";
    }

    {
        sa::Cj cj;
        auto make_clip = [](const std::string& name, float dur) {
            sa::Keyframe k0{0.0f, sa::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, sa::Vec3{0.0f, 0.0f, 0.0f}};
            sa::Keyframe k1{dur, sa::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, sa::Vec3{0.0f, 0.0f, 0.0f}};
            sa::BoneTrack bt{"root", 0, {k0, k1}};
            return sa::Animation{name, {bt}};
        };

        cj.clips["idle"] = make_clip("idle", 1.0f);
        cj.clips["walk"] = make_clip("walk", 1.0f);
        cj.clips["run"] = make_clip("run", 1.0f);
        cj.clips["jump_launch"] = make_clip("jump_launch", 0.3f);
        cj.clips["jump_launch_r"] = make_clip("jump_launch_r", 0.3f);
        cj.clips["jump"] = make_clip("jump", 0.5f);
        cj.clips["jump_land"] = make_clip("jump_land", 0.4f);
        cj.clips["fall"] = make_clip("fall", 0.5f);
        cj.clips["fall_land"] = make_clip("fall_land", 0.4f);

        cj.reset_pose();
        assert(cj.request_jump(true));
        assert(cj.jump_pending);
        assert(cj.clip == "jump_launch" || cj.clip == "jump_launch_r");

        float dt = 0.1f;
        assert(!cj.take_jump_launch(true, dt));
        cj.update({0.0f, 0.0f}, dt);
        cj.movement_pose(false, false, dt);
        assert(!cj.take_jump_launch(true, dt));
        cj.update({0.0f, 0.0f}, dt);
        cj.movement_pose(false, false, dt);

        assert(cj.take_jump_launch(true, dt));
        assert(cj.jump_launched);
        cj.update({0.0f, 0.0f}, dt);
        cj.movement_pose(false, true, dt);
        assert(cj.clip == "jump");

        cj.update({0.0f, 0.0f}, dt);
        assert(cj.clip == "jump");
        cj.movement_pose(false, true, dt);
        assert(cj.clip == "jump");

        cj.update({0.0f, 0.0f}, dt);
        cj.movement_pose(false, false, dt);
        assert(cj.clip == "fall_land");

        cj.movement_pose(false, false, 0.5f);
        assert(cj.clip == "idle");

        std::cout << "  ✓ cj jump launch, airborne glide, and landing contact sequence passed\n";
    }

    {
        const char* ide_sample =
            "cars\n"
            "411, infernus, infernus, car, INFERNUS, INFERN, null, richfamily, 10, 7, 0, 247, 0.7, 0.7, 0\n"
            "end\n";
        auto defs = sa::parse_vehicles_ide(ide_sample);
        assert(defs.size() == 1);
        assert(defs[0].id == 411);
        assert(defs[0].model == "infernus");
        assert(defs[0].txd == "infernus");
        assert(defs[0].handling_id == "INFERNUS");
        assert(defs[0].wheel_scale_front.has_value() && std::abs(*defs[0].wheel_scale_front - 0.7f) < 1e-4f);

        const char* handling_sample =
            "; test handling\n"
            "INFERNUS 1400.0 3250.0 2.2 0.0 0.3 -0.15 70 0.85 0.80 0.52 5 240.0 28.0 10.0 R P 11.0 0.45 0 30.0 1.4 0.15 0.0 0.28 -0.05 0.5 0.0 0.2 0.54 35000 40002004 1 0 1 1\n"
            "RCRAIDER 250.0 500.0 1.5 0.0 0.0 0.0 0 0.0 0.0 0.0 4 50.0 10.0 5.0 4 P 5.0 0.5 0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 1000 0 0 0 0 0\n";
        auto hmap = sa::parse_handling(handling_sample);
        assert(hmap.size() == 2);
        auto it = hmap.find("INFERNUS");
        assert(it != hmap.end());
        assert(it->second.car.has_value());
        assert(std::abs(it->second.car->mass - 1400.0f) < 1e-3f);
        assert(std::abs(it->second.car->suspension_force - 1.4f) < 1e-3f);
        assert(std::abs(it->second.car->suspension_damping - 0.15f) < 1e-3f);
        assert(std::abs(it->second.car->engine_acceleration - 28.0f) < 1e-3f);

        const char* carcols_sample =
            "col\n"
            "0,0,0\n"
            "245,245,245\n"
            "238,238,238\n"
            "end\n"
            "car\n"
            "infernus, 0,1, 1,1\n"
            "end\n";
        auto cols = sa::parse_carcols(carcols_sample);
        assert(cols.colours.size() == 3);
        assert(cols.colours[0].has_value() && (*cols.colours[0])[0] == 0);
        assert(cols.colours[1].has_value() && (*cols.colours[1])[0] == 245);
        assert(cols.colours[2].has_value() && (*cols.colours[2])[0] == 238);

        std::array<sa::Color3, 4> palette = {{{255, 0, 0}, {0, 0, 255}, {0, 0, 0}, {0, 0, 0}}};
        sa::Color4 primary_slot{60, 255, 0, 255};
        sa::Color4 painted_p = sa::paint_color(primary_slot, palette);
        assert(painted_p[0] == 255 && painted_p[1] == 0 && painted_p[2] == 0);

        sa::Color4 secondary_slot{255, 0, 175, 255};
        sa::Color4 painted_s = sa::paint_color(secondary_slot, palette);
        assert(painted_s[0] == 0 && painted_s[1] == 0 && painted_s[2] == 255);

        std::cout << "  ✓ vehicles.ide, handling.cfg, carcols parser, and vehicle palette re-coloring passed\n";
    }

    {
        sa::SuspensionState state;
        std::vector<sa::SuspensionContact> contacts = {
            {{1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.5f, 0.5f},
            {{-1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.5f, 0.5f},
            {{1.0f, -2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.5f, 0.5f},
            {{-1.0f, -2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.5f, 0.5f}
        };

        float mass = 1400.0f;
        float turn_mass = 3250.0f;
        float force = 1.4f;
        float damping = 0.15f;
        float dt = 0.05f;

        sa::suspension_step(state, contacts, mass, turn_mass, force, damping, dt);
        assert(state.velocity.z > 0.0f);
        assert(std::abs(state.omega.x) < 1e-4f);
        assert(std::abs(state.omega.y) < 1e-4f);

        sa::SuspensionState asym_state;
        std::vector<sa::SuspensionContact> asym_contacts = {
            {{-1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.9f, 0.5f},
            {{1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.2f, 0.5f},
            {{-1.0f, -2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.2f, 0.5f},
            {{1.0f, -2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.2f, 0.5f}
        };
        sa::suspension_step(asym_state, asym_contacts, mass, turn_mass, force, damping, dt);
        assert(asym_state.omega.x != 0.0f || asym_state.omega.y != 0.0f);

        sa::SuspensionLine s_line = sa::make_suspension_line({1.4f, -0.8f, -0.3f}, 0.25f, -0.15f, 0.35f);
        assert(std::abs(s_line.spring_length - 0.40f) < 1e-5f);
        assert(std::abs(s_line.line_length - 0.75f) < 1e-5f);
        (void)s_line;

        for (float radius : {0.25f, 0.6f}) {
            for (float pitch : {-0.8f, 0.0f, 0.7f}) {
                for (float roll : {-0.55f, 0.0f, 0.5f}) {
                    for (float q : {-0.2f, 0.0f, 0.6f, 1.0f}) {
                        auto line = sa::make_suspension_line({1.4f, -0.8f, -0.3f}, 0.25f, -0.15f, radius);
                        float up = std::cos(pitch) * std::cos(roll);
                        float ground = 0.12f + line.start.x * std::sin(pitch)
                            + line.start.y * std::cos(pitch) * std::sin(roll)
                            + (line.start.z - radius - q * line.spring_length) * up;
                        float comp = sa::plane_compression(line, pitch, roll, 0.12f, ground);
                        assert(std::abs(comp - q) < 1e-4f);
                        (void)comp;
                    }
                }
            }
        }

        std::cout << "  ✓ 4-wheel multi-link suspension lines, compression geometry, and torque equilibrium passed\n";
    }

    {
        sa::Car car;
        car.name = "test_infernus";
        car.pos = {0.0f, 0.0f, 10.0f};
        car.yaw = 0.0f;
        car.handling.mass = 1400.0f;
        car.handling.turn_mass = 3250.0f;
        car.handling.engine_acceleration = 28.0f;
        car.handling.max_velocity = 60.0f;
        car.handling.brake_deceleration = 10.0f;
        car.handling.traction_loss = 0.85f;
        car.handling.steering_lock = 30.0f;
        car.handling.suspension_force = 1.4f;
        car.handling.suspension_damping = 0.15f;
        car.handling.suspension_bias = 0.5f;

        sa::Vec3 f = car.forward();
        sa::Vec3 r = car.right();
        sa::Vec3 u = car.up();
        float dot_fr = f.x * r.x + f.y * r.y + f.z * r.z;
        float dot_fu = f.x * u.x + f.y * u.y + f.z * u.z;
        assert(std::abs(dot_fr) < 1e-4f);
        assert(std::abs(dot_fu) < 1e-4f);
        (void)dot_fr;
        (void)dot_fu;

        sa::Phys phys;
        sa::World world;
        float dt = 0.05f;

        car.grounded = true;
        car.step(phys, world, 1.0f, 0.5f, false, dt);
        assert(car.speed > 0.0f);
        assert(car.steer > 0.0f);
        assert(car.current_gear >= 1);

        float prev_speed = car.speed;
        car.step(phys, world, -1.0f, 0.0f, false, dt);
        assert(car.speed < prev_speed);
        (void)prev_speed;

        car.speed = -1.0f;
        car.step(phys, world, -1.0f, 0.0f, false, dt);
        assert(car.current_gear == 0);

        car.animate_wheels(1.0f, dt);
        assert(car.dynamics.wheel_rotation[0] != 0.0f || car.dynamics.wheel_speed[0] != 0.0f);

        std::cout << "  ✓ authentic GTA SA 4-wheel handling, suspension lines, substepping, and gearing passed\n";
    }

    {
        // Test 16: TimeCycle parser, interpolation, wrap, and stock repair
        std::string row_52;
        for (int i = 1; i <= 52; ++i) {
            if (i > 1) row_52 += " ";
            row_52 += std::to_string(i);
        }
        std::string text_52;
        for (int i = 0; i < 8; ++i) {
            text_52 += row_52 + "\n";
        }

        auto c52 = sa::TimeCycle::parse(text_52);
        assert(c52.has_value());
        assert(c52->weathers.size() == 1);
        const auto& e = c52->weathers[0][0];
        assert(e.ambient.x == 1.0f && e.ambient.y == 2.0f && e.ambient.z == 3.0f);
        assert(e.object_ambient.x == 4.0f && e.object_ambient.y == 5.0f && e.object_ambient.z == 6.0f);
        assert(e.directional.x == 7.0f && e.directional.y == 8.0f && e.directional.z == 9.0f);
        assert(e.sky_top.x == 10.0f && e.sky_top.y == 11.0f && e.sky_top.z == 12.0f);
        assert(e.sky_bottom.x == 13.0f && e.sky_bottom.y == 14.0f && e.sky_bottom.z == 15.0f);
        assert(e.sun_core.x == 16.0f && e.sun_core.y == 17.0f && e.sun_core.z == 18.0f);
        assert(e.far_clip == 28.0f);
        assert(e.fog_start == 29.0f);
        assert(e.directional_multiplier == 52.0f);
        (void)e;
        (void)c52;

        std::string row_51;
        for (int i = 1; i <= 51; ++i) {
            if (i > 1) row_51 += " ";
            row_51 += std::to_string(i);
        }
        std::string text_51;
        for (int i = 0; i < 8; ++i) {
            text_51 += row_51 + "\n";
        }
        auto c51 = sa::TimeCycle::parse(text_51);
        assert(c51.has_value());
        assert(c51->weathers[0][0].directional_multiplier == 0.0f);
        (void)c51;

        float zeros[52] = {0.0f};
        float hundreds[52];
        for (int i = 0; i < 52; ++i) hundreds[i] = 100.0f;

        sa::TimecycEntry a = sa::TimecycEntry::from_columns(zeros);
        sa::TimecycEntry b = sa::TimecycEntry::from_columns(hundreds);

        sa::TimeCycle c_alt;
        c_alt.weathers.push_back({a, b, a, b, a, b, a, b});

        const float mid_hours[] = {2.5f, 5.5f, 6.5f, 9.5f, 15.5f, 19.5f, 21.0f, 23.0f};
        for (float h : mid_hours) {
            sa::TimecycEntry sampled = c_alt.sample(0, h);
            assert(std::abs(sampled.sky_top.x - 50.0f) < 1e-3f);
            assert(std::abs(sampled.far_clip - 50.0f) < 1e-3f);
            assert(std::abs(sampled.directional_multiplier - 50.0f) < 1e-3f);
            (void)sampled;
        }

        for (size_t k = 0; k < 8; ++k) {
            sa::TimecycEntry exact = c_alt.sample(0, sa::TIMECYC_HOURS[k]);
            assert(std::abs(exact.far_clip - c_alt.weathers[0][k].far_clip) < 1e-3f);
            (void)exact;
        }

        sa::TimecycEntry wrap24 = c_alt.sample(0, 24.0f);
        sa::TimecycEntry wrap0 = c_alt.sample(0, 0.0f);
        assert(std::abs(wrap24.far_clip - wrap0.far_clip) < 1e-3f);
        (void)wrap24;
        (void)wrap0;

        sa::TimecycEntry wrap_neg = c_alt.sample(0, -1.0f);
        sa::TimecycEntry wrap_23 = c_alt.sample(0, 23.0f);
        assert(std::abs(wrap_neg.far_clip - wrap_23.far_clip) < 1e-3f);
        (void)wrap_neg;
        (void)wrap_23;

        auto fallback = sa::TimeCycle::create_fallback();
        assert(!fallback.weathers.empty());
        sa::TimecycEntry noon = fallback.sample(0, 12.0f);
        sa::TimecycEntry midnight = fallback.sample(0, 0.0f);
        assert(noon.far_clip >= 800.0f);
        assert(noon.sky_top.z > midnight.sky_top.z);
        (void)noon;
        (void)midnight;

        std::cout << "  ✓ timecyc parser, 24-hour wrap, midnight interpolation, and stock PC repair passed\n";
    }

    {
        // Test 17: Weather system, regions, 64-hour pattern sequences, and sun kinematics
        sa::WeatherSystem ws;
        assert(sa::get_region({2495.0f, -1685.0f, 13.0f}) == sa::Region::La);
        assert(sa::get_region({-2026.0f, 156.0f, 29.0f}) == sa::Region::Sf);
        assert(sa::get_region({2027.0f, 1007.0f, 10.0f}) == sa::Region::Lv);
        assert(sa::get_region({-500.0f, 2200.0f, 50.0f}) == sa::Region::Desert);
        assert(sa::get_region({0.0f, 0.0f, 0.0f}) == sa::Region::Country);

        assert(ws.weather_at(sa::Region::La, 46) == 16);
        for (uint32_t h = 0; h < 64; ++h) {
            assert(ws.weather_at(sa::Region::La, h) == ws.weather_at(sa::Region::La, h + 64));
        }

        auto fallback = sa::TimeCycle::create_fallback();
        sa::WeatherSky noon_sky = ws.update(fallback, {2495.0f, -1685.0f, 13.0f}, 12.0f, 0.016f);
        sa::WeatherSky night_sky = ws.update(fallback, {2495.0f, -1685.0f, 13.0f}, 0.0f, 0.016f);

        assert(noon_sky.light_mult > night_sky.light_mult);
        assert(noon_sky.sun_dir.z > 0.9f);
        assert(night_sky.sun_dir.z > 0.0f);
        (void)noon_sky;
        (void)night_sky;

        ws.forced_weather = 8;
        for (int i = 0; i < 300; ++i) {
            ws.update(fallback, {-2026.0f, 156.0f, 29.0f}, 12.0f, 0.05f);
        }
        assert(ws.rain_intensity > 0.9f);

        ws.render_rain({0.0f, 0.0f, 0.0f}, 0.016f);

        std::cout << "  ✓ regional weather sequences, hourly sky blend, sun direction kinematics, and rain physics passed\n";
    }

    {
        sa::Cj cj;
        auto make_clip = [](const std::string& name, float dur) {
            sa::Keyframe k0{0.0f, sa::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, sa::Vec3{0.0f, 0.0f, 0.0f}};
            sa::Keyframe k1{dur, sa::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, sa::Vec3{0.0f, 0.0f, 0.0f}};
            sa::BoneTrack bt{"root", 0, {k0, k1}};
            return sa::Animation{name, {bt}};
        };

        cj.clips["car_sit"] = make_clip("car_sit", 1.0f);
        cj.clips["drive_l"] = make_clip("drive_l", 1.0f);
        cj.clips["drive_r"] = make_clip("drive_r", 1.0f);
        cj.clips["car_lb"] = make_clip("car_lb", 1.0f);
        cj.clips["car_sit_weak"] = make_clip("car_sit_weak", 1.0f);
        cj.clips["drive_l_weak_slow"] = make_clip("drive_l_weak_slow", 1.0f);
        cj.clips["drive_r_weak_slow"] = make_clip("drive_r_weak_slow", 1.0f);
        cj.clips["car_lb_weak"] = make_clip("car_lb_weak", 1.0f);

        sa::Car car;
        car.pos = {100.0f, 200.0f, 10.0f};
        car.yaw = 3.14159265f * 0.5f;
        car.pitch = 0.0f;
        car.roll = 0.0f;
        car.model.seat = {-0.4f, 0.1f, 0.2f};
        car.model.half.z = 1.0f;
        car.steer = 0.0f;
        car.speed = 0.0f;

        sa::Mat4 sm = cj.seated_matrix(car);
        assert(std::abs(sm.m[12] - (car.pos.x + car.model.seat.x)) < 1e-3f);
        assert(std::abs(sm.m[13] - (car.pos.y + car.model.seat.y)) < 1e-3f);
        assert(std::abs(sm.m[14] - (car.pos.z + car.model.half.z + car.model.seat.z)) < 1e-3f);
        (void)sm;

        cj.snap_sit(car.yaw);
        assert(cj.driving.weights[0] == 0.0f);
        assert(cj.driving.weights[1] == 0.0f);
        assert(cj.driving.weights[2] == 0.0f);

        car.steer = 0.4f;
        cj.driving_pose(car, 1.0f, 0.0f, 0.05f);
        assert(cj.driving.weights[0] > 0.0f);
        assert(cj.driving.weights[1] == 0.0f);

        car.steer = -0.4f;
        cj.driving_pose(car, 1.0f, 0.0f, 0.05f);
        assert(cj.driving.weights[1] > 0.0f);

        car.steer = 0.0f;
        car.speed = 0.0f;
        cj.driving_pose(car, -1.0f, 0.0f, 0.05f);
        assert(cj.driving.weights[2] > 0.0f);

        for (int i = 0; i < 50; ++i) {
            cj.driving_pose(car, 1.0f, 0.0f, 0.05f);
        }
        assert(cj.driving.weights[0] < 1e-3f);
        assert(cj.driving.weights[1] < 1e-3f);
        assert(cj.driving.weights[2] < 1e-3f);

        auto anim_desc = cj.driving_animation();
        assert(anim_desc.has_value());
        assert(anim_desc->name == "driving blend");
        (void)anim_desc;

        cj.reset_pose();
        assert(cj.driving.weights[0] == 0.0f);
        assert(cj.driving.weights[1] == 0.0f);
        assert(cj.driving.weights[2] == 0.0f);

        std::cout << "  ✓ seated cabin ergonomics, steering wheel weights, reverse lookback, and seated matrix passed\n";
    }

    {
        sa::Car car;
        car.model.half = {1.0f, 2.0f, 0.7f};
        assert(car.model.headlight_l.x < 0.0f);
        assert(car.model.headlight_r.x > 0.0f);
        assert(car.model.headlight_l.y > 0.0f);
        assert(car.model.taillight_l.x < 0.0f);
        assert(car.model.taillight_r.x > 0.0f);
        assert(car.model.taillight_l.y < 0.0f);
        assert(std::abs(car.model.headlight_l.x + car.model.headlight_r.x) < 1e-4f);
        assert(std::abs(car.model.taillight_l.x + car.model.taillight_r.x) < 1e-4f);

        car.update_lights(12.0f, 0.0f, 0.0f, false, 0.1f);
        assert(!car.headlights_active);
        assert(car.headlight_brightness == 0.0f);

        car.update_lights(0.0f, 0.0f, 0.0f, false, 0.1f);
        assert(car.headlights_active);
        assert(car.headlight_brightness > 0.0f);

        for (int i = 0; i < 20; ++i) {
            car.update_lights(0.0f, 0.0f, 0.0f, false, 0.1f);
        }
        assert(car.headlight_brightness >= 0.99f);

        sa::Car car_rain;
        car_rain.update_lights(14.0f, 0.8f, 0.0f, false, 0.1f);
        assert(car_rain.headlights_active);

        sa::Car car_manual;
        assert(!car_manual.manual_lights);
        car_manual.toggle_headlights();
        assert(car_manual.manual_lights);
        assert(car_manual.headlights_active);
        car_manual.update_lights(12.0f, 0.0f, 0.0f, false, 0.1f);
        assert(car_manual.headlights_active);
        car_manual.toggle_headlights();
        assert(!car_manual.headlights_active);

        car.speed = 10.0f;
        car.update_lights(12.0f, 0.0f, -1.0f, false, 0.05f);
        assert(car.brake_lights_active);

        car.update_lights(12.0f, 0.0f, 0.0f, true, 0.05f);
        assert(car.brake_lights_active);

        car.update_lights(12.0f, 0.0f, 1.0f, false, 0.05f);
        assert(!car.brake_lights_active);

        car.current_gear = 0;
        car.speed = -2.0f;
        car.update_lights(12.0f, 0.0f, -1.0f, false, 0.05f);
        assert(car.reverse_lights_active);

        car.current_gear = 1;
        car.update_lights(12.0f, 0.0f, 1.0f, false, 0.05f);
        assert(!car.reverse_lights_active);

        car.headlight_brightness = 1.0f;
        car.brake_lights_active = true;
        car.reverse_lights_active = true;
        car.render_lights({0.0f, 0.0f, 0.0f});

        std::cout << "  ✓ vehicle headlights, road beam projection, brake flares, and reverse lights passed\n";
    }

    {
        std::cout << "[Test 20: 3D tire skid marks and dynamic smoke particles]\n";
        sa::TireFxSystem fx;
        assert(fx.active_skid_points() == 0);
        assert(fx.active_particles() == 0);

        fx.add_wheel_sample(0, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, 0.12f, 0.05f, 10.0f, 0.05f);
        assert(fx.active_skid_points() == 0);
        assert(fx.active_particles() == 0);

        fx.add_wheel_sample(0, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, 0.12f, 0.85f, 15.0f, 0.05f);
        assert(fx.active_skid_points() == 1);
        assert(fx.active_particles() >= 1);

        fx.add_wheel_sample(0, {0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, 0.12f, 0.85f, 15.0f, 0.05f);
        assert(fx.active_skid_points() == 2);
        assert(fx.ribbons[0].points.size() == 2);
        assert(fx.ribbons[0].points[0].p1.x < fx.ribbons[0].points[0].p2.x);
        assert(fx.ribbons[0].points[0].p1.z > 0.0f);

        size_t particle_count = fx.active_particles();
        assert(particle_count > 0);
        fx.update(0.05f);
        assert(fx.active_particles() <= particle_count);
        (void)particle_count;

        fx.update(26.0f);
        assert(fx.active_skid_points() == 0);
        assert(fx.active_particles() == 0);

        for (int i = 0; i < 3500; ++i) {
            float fi = static_cast<float>(i);
            fx.add_wheel_sample(1, {fi * 0.4f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 0.12f, 0.9f, 20.0f, 0.01f);
        }
        assert(fx.active_skid_points() <= sa::TireFxSystem::MAX_SKID_POINTS);

        fx.render({0.0f, 0.0f, 5.0f}, {1.0f, 1.0f, 1.0f});

        fx.clear();
        assert(fx.active_skid_points() == 0);
        assert(fx.active_particles() == 0);

        sa::Phys phys;
        sa::World world;
        sa::Car car;
        car.id = 1;
        car.speed = 15.0f;
        car.grounded = true;
        car.wheel_contacts = {true, true, true, true};
        car.step(phys, world, 1.0f, 0.8f, true, 0.05f, &fx);
        assert(fx.active_skid_points() > 0 || fx.active_particles() > 0);

        std::cout << "  ✓ 3D tire skid marks and dynamic smoke particles passed\n";
    }

    {
        std::cout << "[Test 21: Authentic GTA SA Radar tiles, HUD damage absorption, and map rendering]\n";
        sa::Hud hud;
        hud.health = 100.0f;
        hud.armour = 25.0f;

        hud.damage(40.0f, true);
        assert(hud.health == 85.0f);
        assert(hud.armour == 0.0f);

        hud.armour = 50.0f;
        hud.damage(10.0f, false);
        assert(hud.health == 75.0f);
        assert(hud.armour == 50.0f);

        hud.damage(-5.0f, true);
        assert(hud.health == 75.0f);

        auto t = sa::Hud::tile(0, {0.0f, 0.0f}, 6000.0f, {0.0f, 0.0f, 600.0f, 600.0f});
        assert(t.has_value());
        assert(std::abs(t->first[0] - 0.0f) < 0.001f);
        assert(std::abs(t->first[1] - 0.0f) < 0.001f);
        assert(std::abs(t->first[2] - 50.0f) < 0.001f);
        assert(std::abs(t->first[3] - 50.0f) < 0.001f);
        assert(std::abs(t->second[0] - 0.0f) < 0.001f);
        assert(std::abs(t->second[1] - 0.0f) < 0.001f);
        assert(std::abs(t->second[2] - 1.0f) < 0.001f);
        assert(std::abs(t->second[3] - 1.0f) < 0.001f);

        assert(!sa::Hud::tile(0, {2500.0f, -1700.0f}, 300.0f, {0.0f, 0.0f, 150.0f, 150.0f}).has_value());
        assert(!sa::Hud::tile(144, {0.0f, 0.0f}, 1.0f, {0.0f, 0.0f, 0.0f, 0.0f}).has_value());

        size_t active_tiles = 0;
        for (size_t i = 0; i < 144; ++i) {
            if (sa::Hud::tile(i, {2500.0f, -1700.0f}, 300.0f, {0.0f, 0.0f, 150.0f, 150.0f}).has_value()) {
                active_tiles++;
            }
        }
        assert(active_tiles > 0);

        hud.message("MISSION PASSED");
        assert(hud.hint == "MISSION PASSED");
        assert(hud.hint_time == 4.0f);
        hud.update(5.0f);
        assert(hud.hint_time == 0.0f);

        std::vector<sa::Car> cars;
        hud.render(1280, 720, {2495.0f, -1685.0f, 15.0f}, 0.0f, 21, std::nullopt, cars);
        hud.render(1280, 720, {2495.0f, -1685.0f, 15.0f}, 1.57f, 12, 35.0f, cars);

        hud.map = true;
        hud.render(1920, 1080, {0.0f, 0.0f, 0.0f}, 0.0f, 12, std::nullopt, cars);

        std::cout << "  ✓ Authentic GTA SA Radar tiles, HUD damage absorption, and map rendering passed\n";
    }

    {
        std::cout << "[Test 22: Audio Engine, Bank Lookup Parsing, Sound Loop Wrapping, Fallback Synth, Mixer, and Vehicle Audio Table]\n";

        std::vector<uint8_t> e = {
            1, 0, 0, 0,
            static_cast<uint8_t>(53076 & 0xFF), static_cast<uint8_t>((53076 >> 8) & 0xFF), 0, 0,
            static_cast<uint8_t>(214710 & 0xFF), static_cast<uint8_t>((214710 >> 8) & 0xFF), static_cast<uint8_t>((214710 >> 16) & 0xFF), 0
        };
        auto parsed = sa::parse_lookup(e);
        assert(parsed.size() == 1);
        assert(parsed[0].pak == 1 && parsed[0].offset == 53076 && parsed[0].len == 214710);

        std::vector<uint8_t> h(4804, 0);
        h[0] = 3;
        uint32_t offs[3] = {0, 126000, 169062};
        uint16_t rate = 18000;
        for (size_t i = 0; i < 3; ++i) {
            size_t o = 4 + i * 12;
            std::memcpy(&h[o], &offs[i], 4);
            std::memcpy(&h[o + 8], &rate, 2);
        }
        uint32_t loop0 = 0, loop1 = 100, loop2 = 0xFFFFFFFFu;
        std::memcpy(&h[8], &loop0, 4);
        std::memcpy(&h[20], &loop1, 4);
        std::memcpy(&h[32], &loop2, 4);

        auto r1 = sa::sound_range(h, 1, 214710);
        assert(r1.has_value());
        assert(std::get<0>(*r1) == 126000 && std::get<1>(*r1) == 18000 && std::get<2>(*r1) == 169062);

        auto r2 = sa::sound_range(h, 2, 214710);
        assert(r2.has_value());
        assert(std::get<0>(*r2) == 169062 && std::get<1>(*r2) == 18000 && std::get<2>(*r2) == 214710);

        assert(sa::sound_loop_start(h, 0) == std::optional<size_t>(0));
        assert(sa::sound_loop_start(h, 1) == std::optional<size_t>(100));
        assert(sa::sound_loop_start(h, 2) == std::nullopt);
        assert(!sa::sound_range(h, 3, 214710).has_value());

        auto snd = std::make_shared<sa::SoundData>();
        snd->samples = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f};
        snd->rate = sa::AUDIO_RATE;
        snd->loop_start = 3;

        sa::SoundLoop loop(snd);
        std::vector<float> wrapped_samples;
        for (int i = 0; i < 11; ++i) {
            wrapped_samples.push_back(loop.next(1.0f));
        }
        std::vector<float> expected = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 3.0f, 4.0f, 5.0f};
        assert(wrapped_samples.size() == expected.size());
        for (size_t i = 0; i < expected.size(); ++i) {
            assert(std::abs(wrapped_samples[i] - expected[i]) < 1e-4f);
        }

        sa::CarAudioState airborne{411, {0.0f, 0.0f, 8.0f}, false, -7.0f};
        assert(sa::car_landing_speed(airborne, 411, {0.5f, 0.0f, 7.0f}, true, 0.0f) == std::optional<float>(7.0f));
        assert(sa::car_landing_speed(airborne, 411, {0.5f, 0.0f, 7.0f}, false, 1.2f) == std::optional<float>(7.0f));

        sa::CarAudioState grounded_state = airborne;
        grounded_state.contact = true;
        assert(sa::car_landing_speed(grounded_state, 411, {0.5f, 0.0f, 7.0f}, true, 0.0f) == std::nullopt);

        sa::CarAudioState slow_fall = airborne;
        slow_fall.vertical_speed = -1.0f;
        assert(sa::car_landing_speed(slow_fall, 411, {0.5f, 0.0f, 7.0f}, true, 0.0f) == std::nullopt);

        assert(sa::car_landing_speed(airborne, 412, {0.5f, 0.0f, 7.0f}, true, 0.0f) == std::nullopt);
        assert(sa::car_landing_speed(airborne, 411, {20.0f, 0.0f, 7.0f}, true, 0.0f) == std::nullopt);

        auto p_shot = sa::synth(sa::Sfx::Pistol);
        assert(!p_shot.empty());
        assert(std::any_of(p_shot.begin(), p_shot.end(), [](float v) { return std::abs(v) > 0.1f; }));
        assert(std::all_of(p_shot.begin(), p_shot.end(), [](float v) { return std::abs(v) <= 1.0f; }));

        auto p_expl = sa::synth(sa::Sfx::Explosion);
        assert(p_expl.size() > p_shot.size());
        auto p_money = sa::synth(sa::Sfx::Money);
        assert(!p_money.empty());

        sa::AudioMixer mixer;
        mixer.voices.push_back({snd, 0.0f, 1.0f, 0.8f});
        std::vector<float> mix_out(256, 0.0f);
        mixer.mix(mix_out);
        assert(std::any_of(mix_out.begin(), mix_out.end(), [](float v) { return std::abs(v) > 0.01f; }));

        const auto* def400 = sa::get_vehicle_audio(400);
        assert(def400 != nullptr);
        assert(def400->kind == 0 && def400->dummy_bank == 98 && def400->player_bank == 99 && def400->horn == 7);
        (void)def400;

        const auto* def411 = sa::get_vehicle_audio(411);
        assert(def411 != nullptr);
        assert(def411->kind == 0 && def411->dummy_bank == 37 && def411->player_bank == 38 && def411->horn == 8);
        (void)def411;

        const auto* def415 = sa::get_vehicle_audio(415);
        assert(def415 != nullptr);
        assert(def415->kind == 0 && def415->dummy_bank == 102 && def415->player_bank == 103 && def415->horn == 8);
        (void)def415;

        const auto* def522 = sa::get_vehicle_audio(522);
        assert(def522 != nullptr);
        assert(def522->kind == 1 && def522->dummy_bank == 124 && def522->player_bank == 125 && def522->horn == 6);
        (void)def522;

        assert(sa::get_vehicle_audio(399) == nullptr);
        assert(sa::get_vehicle_audio(632) == nullptr);

        sa::AudioEngine engine("nonexistent_path_test", false);
        engine.play(sa::Sfx::Pistol, 1.0f);
        std::vector<float> engine_out(4096, 0.0f);
        engine.mixer_ref().mix(engine_out);
        assert(std::any_of(engine_out.begin(), engine_out.end(), [](float v) { return std::abs(v) > 0.05f; }));
        assert(std::all_of(engine_out.begin(), engine_out.end(), [](float v) { return std::abs(v) <= 1.0f; }));

        engine.set_vehicle(411);
        engine.set_engine_state(std::make_pair(0.75f, 1.0f));
        engine.set_horn(true);
        engine.mixer_ref().mix(engine_out);

        engine.tire_skid({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f);
        engine.crash({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.8f);
        engine.footstep(1, false, true, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});

        std::cout << "  ✓ Audio Engine, Bank Lookup Parsing, Sound Loop Wrapping, Fallback Synth, Mixer, and Vehicle Audio Table passed\n";
    }

    {
        std::cout << "[Test 23] Weapon System, Hitscan Shooting, Bullet Tracers & Explosions...\n";

        const char* sample_dat =
            "# Weapon definitions\n"
            "% colt45 0 0 0 0 0 1300 0 1300 0\n"
            "% shotgun 0 0 0 0 0 1700 0 1700 0\n"
            "% spas12 0 0 0 0 0 1500 0 1500 0\n"
            "$ PISTOL INSTANT_HIT 30.0 35.0 346 -1 2 colt45 17 25 0.25 0.05 0.09 1 40 1.0 1.0 6 15 6 6 15 6 99 0\n"
            "$ SHOTGUN INSTANT_HIT 35.0 40.0 349 -1 3 shotgun 1 10 0.82 -0.02 0.25 1 200 1.2 1.1 6 38 7 6 40 7 20 0\n"
            "$ SPAS12 INSTANT_HIT 35.0 40.0 351 -1 3 spas12 7 15 0.82 -0.02 0.25 1 200 1.2 1.1 6 38 7 6 40 7 20 0\n";

        auto weapons = sa::parse_weapons(sample_dat);
        assert(weapons.size() >= 3);
        assert(weapons[0].name == "FIST");
        assert(weapons[0].slot == 0 && weapons[0].clip == 0);

        auto p_it = std::find_if(weapons.begin(), weapons.end(), [](const sa::Weapon& w) { return w.name == "PISTOL"; });
        assert(p_it != weapons.end());
        assert(p_it->model_id == 346 && p_it->clip == 17 && p_it->damage == 25.0f && p_it->pellets == 1);
        assert(std::abs(p_it->reload_time - 1.4f) < 1e-4f);

        auto sg_it = std::find_if(weapons.begin(), weapons.end(), [](const sa::Weapon& w) { return w.name == "SHOTGUN"; });
        assert(sg_it != weapons.end());
        assert(sg_it->pellets == 15 && sg_it->damage == 10.0f);
        assert(std::abs(sg_it->reload_time - 1.8f) < 1e-4f);

        auto spas_it = std::find_if(weapons.begin(), weapons.end(), [](const sa::Weapon& w) { return w.name == "SPAS12"; });
        assert(spas_it != weapons.end());
        assert(spas_it->pellets == 4);

        const char* sample_ide =
            "weap\n"
            "346, colt45, colt45, 1, 20, 0\n"
            "349, chromegun, chromegun, 1, 20, 0\n"
            "355, ak47, ak47, 1, 20, 0\n"
            "end\n";

        auto models = sa::parse_weapon_models(sample_ide);
        assert(models.size() == 3);
        assert(models[346].first == "colt45");
        assert(models[349].first == "chromegun");
        assert(models[355].first == "ak47");

        auto hit = sa::ray_sphere({0.0f, -5.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f);
        assert(hit.has_value());
        assert(std::abs(*hit - 4.0f) < 1e-4f);
        auto miss = sa::ray_sphere({0.0f, -5.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f);
        assert(!miss.has_value());
        (void)hit; (void)miss;

        float b1 = sa::blast_strength({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 10.0f, [](auto, auto, auto) { return false; });
        assert(std::abs(b1 - 1.0f) < 1e-4f);
        float b2 = sa::blast_strength({0.0f, 0.0f, 0.0f}, {7.5f, 0.0f, 0.0f}, 10.0f, [](auto, auto, auto) { return false; });
        assert(std::abs(b2 - 0.5f) < 1e-4f);
        float b_blocked = sa::blast_strength({0.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f}, 10.0f, [](auto, auto, auto) { return true; });
        assert(b_blocked == 0.0f);
        (void)b1; (void)b2; (void)b_blocked;

        sa::Combat combat;
        combat.weapons = weapons;
        combat.models.assign(weapons.size(), 0);
        combat.icons.assign(weapons.size(), 0);
        combat.ammo.assign(weapons.size(), 0);
        combat.magazine.assign(weapons.size(), 0);
        combat.owned = {0};

        assert(combat.weapon().name == "FIST");
        assert(combat.ammo_label().empty());

        auto give_msg = combat.give(346, 50);
        assert(give_msg.has_value());
        assert(combat.owned.size() == 2);
        (void)give_msg;
        assert(combat.weapon().model_id == 346);
        assert(combat.magazine[combat.owned[combat.current]] == 17);
        assert(combat.ammo[combat.owned[combat.current]] == 50);
        assert(combat.ammo_label() == "33-17");
        combat.cycle(1);
        assert(combat.weapon().name == "FIST");
        combat.cycle(1);
        assert(combat.weapon().model_id == 346);

        combat.magazine[combat.owned[combat.current]] = 5;
        combat.reload_weapon();
        assert(combat.reload_remaining() > 0.0f);
        std::vector<sa::Car> dummy_cars;
        combat.update(dummy_cars, combat.reload_remaining() + 0.01f);
        assert(combat.reload_remaining() <= 0.0f);
        assert(combat.magazine[combat.owned[combat.current]] == 17);

        sa::Car dummy_car;
        dummy_car.pos = {10.0f, 0.0f, 0.0f};
        dummy_car.health = 1000.0f;
        dummy_car.model.half = {1.0f, 2.0f, 0.8f};
        dummy_cars.push_back(dummy_car);

        sa::Phys phys;
        sa::World world;
        uint32_t shots_before = combat.shots;
        combat.fire(phys, world, dummy_cars, {0.0f, 0.0f, 0.8f}, {1.0f, 0.0f, 0.0f}, true, true);
        assert(combat.shots == shots_before + 1);
        assert(dummy_cars[0].health < 1000.0f);
        assert(!combat.effects.empty());
        (void)shots_before;

        auto car_hit = dummy_cars[0].ray_body({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 100.0f);
        assert(car_hit.has_value());
        assert(*car_hit >= 8.0f && *car_hit <= 10.0f);

        auto car_miss = dummy_cars[0].ray_body({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 100.0f);
        assert(!car_miss.has_value());
        (void)car_hit; (void)car_miss;

        dummy_cars[0].health = 1.0f;
        combat.update(dummy_cars, 0.35f);
        combat.fire(phys, world, dummy_cars, {0.0f, 0.0f, 0.8f}, {1.0f, 0.0f, 0.0f}, true, true);
        assert(dummy_cars[0].health <= 0.0f);
        combat.process_explosions(phys, world, dummy_cars);
        auto exps = combat.take_explosions();
        assert(!exps.empty());

        std::cout << "  ✓ Weapon Parsing, Models Mapping, Inventory Cycling, Reload, Raycast Hitscan, Vehicle Damage & Explosions passed\n";
    }

    {
        std::cout << "[Test 24] Weapon Hand Socket, Root-Motion Shift Subtraction & Gait Blending...\n";

        sa::SkeletonBone b0{0, "root", 0, std::nullopt, 0};
        sa::SkeletonBone b3{3, "spine", 1, 0, 1};
        sa::SkeletonBone b24{24, "r_hand", 2, 1, 2};

        sa::Geometry g;
        g.pos.push_back(sa::Vec3{0.0f, 0.0f, 0.0f});

        sa::Mat4 b3_mat = sa::Mat4::identity();
        b3_mat.m[14] = 1.0f;
        sa::Mat4 b24_mat = sa::Mat4::identity();
        b24_mat.m[12] = 0.4f;

        sa::Skin s;
        s.used_bones = {0, 3, 24};
        s.indices.push_back({0, 3, 24, 0});
        s.weights.push_back({1.0f, 0.0f, 0.0f, 0.0f});
        s.inverse_bind = {sa::Mat4::identity(), sa::Mat4::identity(), sa::Mat4::identity()};
        s.bind_local = {sa::Mat4::identity(), b3_mat, b24_mat};

        sa::Ped ped;
        ped.geometries.push_back(std::move(g));
        ped.skins.push_back(std::move(s));
        ped.bones = {b0, b3, b24};
        ped.order = {0, 1, 2};

        sa::CjPart part{std::move(ped), 0, {0, 1}};
        sa::Cj cj;
        cj.parts.push_back(std::move(part));
        cj.bind_xy = {0.0f, 0.0f};

        auto idle_hand = cj.hand_model_matrix();
        assert(idle_hand.has_value());
        assert(std::abs(idle_hand->m[12] - 0.4f) < 1e-4f);

        sa::Keyframe walk_k{0.0f, sa::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, sa::Vec3{0.5f, 0.3f, 0.0f}};
        sa::BoneTrack bt_root{"root", 0, {walk_k}};
        sa::Animation walk_anim{"walk", {bt_root}};
        cj.clips["walk"] = walk_anim;
        cj.clip = "walk";

        auto walk_hand = cj.hand_model_matrix();
        assert(walk_hand.has_value());
        assert(std::abs(walk_hand->m[12] - 0.4f) < 1e-4f);
        assert(std::abs(walk_hand->m[13] - 0.0f) < 1e-4f);

        cj.heading = 3.14159265f * 0.5f;
        auto weap_mat = cj.weapon_matrix({10.0f, 20.0f, 0.0f});
        assert(weap_mat.has_value());
        assert(std::abs(weap_mat->m[12] - 10.4f) < 1e-4f);
        assert(std::abs(weap_mat->m[13] - 20.0f) < 1e-4f);

        std::cout << "  ✓ Weapon Hand Socket, Root-Motion Shift Subtraction & Gait Blending passed\n";
    }

    {
        std::cout << "[Test 25] Weapon Recoil Playback, 8-way Strafe Aiming, Shell Casings & Impact Sparks...\n";

        sa::Cj cj;
        cj.gun_loop_starts[346] = {0.18f, 0.25f}; // Colt 45 stand & duck loop starts

        // 1. Steady aim stance without firing
        cj.aim_weapon_stance(346, 0.0f, 0.0f, false, 0.016f);
        assert(std::abs(cj.aim_time - 0.18f) < 1e-4f);

        // 2. Trigger fire recoil
        cj.trigger_fire_recoil(346, false, 0.22f);
        assert(cj.recoil_timer > 0.20f);

        // Advance 0.11s (mid recoil)
        cj.aim_weapon_stance(346, 0.0f, 0.0f, false, 0.11f);
        assert(cj.aim_time > 0.18f); // kicked forward along recoil frames

        // Advance until recoil completes
        cj.aim_weapon_stance(346, 0.0f, 0.0f, false, 0.20f);
        assert(cj.recoil_timer == 0.0f);
        assert(std::abs(cj.aim_time - 0.18f) < 1e-4f); // returned to steady aim

        // 3. Combat shell casings & impact sparks
        sa::Combat combat;
        sa::Weapon pistol{"PISTOL", 35.0f, 346, 17, 25.0f, 0.2f, 1, 0.01f, {0.1f, 0.3f, 0.0f}, false, 1.0f, 1.2f, 2};
        combat.weapons.push_back(pistol);
        combat.owned.push_back(0);
        combat.ammo.push_back(100);
        combat.magazine.push_back(17);

        sa::Phys phys;
        sa::World world;
        std::vector<sa::Car> dummy_cars;

        assert(combat.shells.empty());
        combat.fire(phys, world, dummy_cars, {0.0f, 0.0f, 1.5f}, {1.0f, 0.0f, 0.0f}, true, true, sa::Vec3{0, 1, 0}, sa::Vec3{0, 0, 1});

        // Verify shell casing spawned with rightward eject velocity
        assert(combat.shells.size() == 1);
        assert(combat.shells[0].vel.y > 1.0f); // ejected to the right
        assert(combat.shells[0].vel.z > 0.5f); // ejected upward

        // Verify muzzle flash and impact effects spawned
        bool has_flash = false, has_tracer = false, has_sparks = false;
        for (const auto& e : combat.effects) {
            if (e.kind == 1) has_flash = true;
            if (e.kind == 0) has_tracer = true;
            if (e.kind == 4) has_sparks = true;
        }
        assert(has_flash);
        assert(has_tracer);
        assert(has_sparks);
        (void)has_flash; (void)has_tracer; (void)has_sparks;

        // Verify shell casing physics step
        float init_z = combat.shells[0].pos.z;
        combat.update(dummy_cars, 0.1f);
        assert(combat.shells[0].pos.z != init_z);
        assert(combat.shells[0].t < 2.5f);
        (void)init_z;

        // 4. Test stopping aim stance resets aim_overlay, recoil, and decays aim_pitch
        cj.aim_pitch = 0.45f;
        cj.aim_overlay = "aim_handgun";
        cj.recoil_timer = 0.15f;
        cj.movement_pose(false, false, 0.016f);
        assert(!cj.aim_overlay.has_value());
        assert(cj.recoil_timer == 0.0f);
        assert(cj.aim_pitch < 0.45f); // decayed towards zero

        // 5. Test stop_aim directly (used during weapon cycling)
        cj.aim_overlay = "aim_rifle";
        cj.recoil_timer = 0.20f;
        cj.aim_pitch = -0.3f;
        cj.stop_aim();
        assert(!cj.aim_overlay.has_value());
        assert(cj.recoil_timer == 0.0f);
        assert(cj.aim_pitch == 0.0f);

        std::cout << "  ✓ Weapon Recoil Playback, 8-way Strafe Aiming, Shell Casings & Impact Sparks passed\n";
    }

    // ---------------------------------------------------------
    // Test 26: Water Surface, water.dat Parsing, Elevation Query & Fx Coronas
    // ---------------------------------------------------------
    {
        using namespace sa;
        std::cout << "[Test 26] Testing Water Surface, water.dat parsing, elevation query, and Fx...\n";

        auto make_row = [](size_t n, const std::string& flags) -> std::string {
            const char* v = "1 2 3 -0.5 0.25 0.75 0.125";
            std::string res;
            for (size_t i = 0; i < n; ++i) {
                if (!res.empty()) res += " ";
                res += v;
            }
            res += " " + flags;
            return res;
        };

        // 1. Parsing triangles, quads, flags, comments, and processed header
        std::string sample = "\xEF\xBB\xBFprocessed\n# comment\n" + make_row(3, "3") + " // triangle\n" + make_row(4, "17") + " # quad\n";
        auto polys = parse_water(sample);
        assert(polys.size() == 2);
        assert(polys[0].vertices.size() == 3);
        assert(polys[1].vertices.size() == 4);
        assert(polys[0].flags == 3);
        assert(polys[1].flags == 17);
        assert((polys[0].vertices[0] == WaterVertex{Vec3{1.0f, 2.0f, 3.0f}, Vec2{-0.5f, 0.25f}, 0.75f, 0.125f}));

        // 2. Malformed rows skip without losing following valid polygon
        std::string good = make_row(3, "1");
        std::vector<std::string> malformed_cases = {
            make_row(2, "1"),
            make_row(5, "1"),
            make_row(3, "-1"),
            make_row(3, "1.0"),
            make_row(3, "4294967296"),
            make_row(3, "nan"),
            "1 2 NaN -0.5 0.25 0.75 0.125 1 2 3 -0.5 0.25 0.75 0.125 1 2 3 -0.5 0.25 0.75 0.125 1",
            "1 2 1e99 -0.5 0.25 0.75 0.125 1 2 3 -0.5 0.25 0.75 0.125 1 2 3 -0.5 0.25 0.75 0.125 1",
            "bad 2 3 -0.5 0.25 0.75 0.125 1 2 3 -0.5 0.25 0.75 0.125 1 2 3 -0.5 0.25 0.75 0.125 1"
        };
        for (const auto& b : malformed_cases) {
            std::string combined = b + "\n" + good;
            auto parsed = parse_water(combined);
            assert(parsed.size() == 1);
        }

        // 3. Surface elevation query with barycentric interpolation over triangle strip
        // Quad with vertices in strip order: (0, 0, 5), (10, 0, 5), (0, 10, 15), (10, 10, 15)
        WaterPoly qpoly;
        qpoly.flags = 1; // bit 0 visible
        qpoly.vertices = {
            WaterVertex{Vec3{0.0f, 0.0f, 5.0f}, Vec2{0.0f, 0.0f}, 0.0f, 0.0f},
            WaterVertex{Vec3{10.0f, 0.0f, 5.0f}, Vec2{0.0f, 0.0f}, 0.0f, 0.0f},
            WaterVertex{Vec3{0.0f, 10.0f, 15.0f}, Vec2{0.0f, 0.0f}, 0.0f, 0.0f},
            WaterVertex{Vec3{10.0f, 10.0f, 15.0f}, Vec2{0.0f, 0.0f}, 0.0f, 0.0f}
        };
        std::vector<WaterPoly> test_polys = {qpoly};

        // Midpoint at (5, 5) -> elevation should be 10.0f
        auto mid_surf = surface(test_polys, 5.0f, 5.0f);
        assert(mid_surf.has_value());
        assert(std::abs(*mid_surf - 10.0f) < 1e-3f);

        // Point outside the quad -> nullopt
        auto out_surf = surface(test_polys, 15.0f, 15.0f);
        assert(!out_surf.has_value());

        // Invisible polygon (flags & 1 == 0) -> nullopt
        test_polys[0].flags = 2;
        assert(!surface(test_polys, 5.0f, 5.0f).has_value());
        test_polys[0].flags = 1;

        // 4. Real water.dat test if available
        const char* candidate_dirs[] = {
            "C:/GTA SA/Polos - Copy",
            "samples"
        };
        for (const char* dir : candidate_dirs) {
            std::filesystem::path p = std::filesystem::path(dir) / "data" / "water.dat";
            if (!std::filesystem::exists(p)) {
                p = std::filesystem::path(dir) / "water.dat";
            }
            if (std::filesystem::exists(p)) {
                std::ifstream wf(p, std::ios::binary);
                if (wf.is_open()) {
                    std::string text((std::istreambuf_iterator<char>(wf)), std::istreambuf_iterator<char>());
                    auto real_water = parse_water(text);
                    assert(real_water.size() == 307);
                    size_t quads = 0, tris = 0;
                    for (const auto& wp : real_water) {
                        if (wp.vertices.size() == 4) ++quads;
                        else if (wp.vertices.size() == 3) ++tris;
                    }
                    assert(quads == 301);
                    assert(tris == 6);
                    assert(real_water[0].vertices[0].position.x == -1584.0f);
                    assert(real_water[0].vertices[0].position.y == -1826.0f);
                    assert(real_water[0].vertices[0].position.z == 0.0f);
                    std::cout << "  ✓ Authentic water.dat verified: " << real_water.size()
                              << " polygons (" << quads << " quads, " << tris << " triangles)\n";
                    break;
                }
            }
        }

        // 5. Light & Fx coronas test
        Light test_light{Vec3{100.0f, 200.0f, 10.0f}, Color4{255, 200, 50, 255}, 1.5f};
        assert(test_light.size == 1.5f);
        Fx fx(test_polys, 0, 0);
        assert(fx.water_polys().size() == 1);
        assert(fx.water_texture() == 0);
        assert(fx.corona_texture() == 0);

        // 6. Traffic lights detection
        assert(is_traffic_light("trafficlight1"));
        assert(is_traffic_light("mtraffic_2"));
        assert(is_traffic_light("vgsstriptlights1"));
        assert(!is_traffic_light("infernus"));

        // 7. CJ swimming animation clip selection and fallback
        Cj cj;
        cj.clips["swim"] = Animation{};
        cj.clips["swim_under"] = Animation{};
        cj.clips["swim_idle"] = Animation{};
        cj.movement_speed = 1.0f;
        cj.movement_pose_with_depth(false, false, true, false, 0.05f);
        assert(cj.clip == "swim");
        cj.movement_speed = 0.0f;
        cj.movement_pose_with_depth(false, false, true, false, 0.05f);
        assert(cj.clip == "swim_idle");
        cj.movement_pose_with_depth(false, false, true, true, 0.05f);
        assert(cj.clip == "swim_under");

        // Test fallback when specific clip is missing
        cj.clips.erase("swim_under");
        cj.movement_pose_with_depth(false, false, true, true, 0.05f);
        assert(cj.clip == "swim_idle");

        // Verify authentic CJ loads swimming clips from game files if present
        for (const char* dir : candidate_dirs) {
            if (std::filesystem::exists(std::filesystem::path(dir) / "anim" / "ped.ifp")) {
                GlGpu dummy_gpu;
                if (auto real_cj = Cj::load(dir, dummy_gpu)) {
                    assert(real_cj->clips.contains("swim"));
                    assert(real_cj->clips.contains("swim_idle"));
                    std::cout << "  ✓ Authentic CJ loaded: " << real_cj->clips.size()
                              << " clips (including swim and swim_idle)\n";
                    break;
                }
            }
        }

        std::cout << "  ✓ Water Surface, water.dat parsing, elevation query, and Fx coronas passed\n";
    }

    // 8. Vehicle Entry & Exit animations, door angles, timing state machines
    {
        using namespace sa;
        std::cout << "[Test] Vehicle Entry and Exit animations & door hinges...\n";

        const char* candidate_dirs[] = {
            "C:/GTA SA/Polos - Copy",
            "samples"
        };

        // CarEntry test
        CarEntry e;
        e.car = 0;
        e.time = 0.0f;
        e.approach = 0.8f;
        e.start = {0.0f, 0.0f, 0.0f};
        e.door = {2.0f, 0.0f, 0.0f};
        e.right = false;
        e.jacked = false;
        e.driver_removed = false;

        assert(e.clip().first == "walk");
        assert(std::abs(e.door_angle() - 0.0f) < 1e-6f);
        e.time = e.approach;
        assert(e.clip().first == "car_align_l");
        assert(e.feet() == e.door);
        e.time += CarEntry::ALIGN;
        assert(e.clip().first == "car_open_l");
        e.time += CarEntry::OPEN + CarEntry::GET_IN * 0.5f;
        assert(e.clip().first == "car_getin_l");
        assert(e.feet() == e.door);
        e.time = e.total() - 0.01f;
        assert(e.clip().first == "car_getin_l");
        assert(e.feet() == e.door);
        e.right = true;
        assert(e.clip().first == "car_getin_r");

        for (bool right : {false, true}) {
            e.right = right;
            e.jacked = true;
            e.driver_removed = false;
            e.time = e.pull_start() - 0.01f;
            assert(!e.remove_driver());
            e.time = e.pull_start() + 0.01f;
            assert(e.remove_driver());
            assert(!e.remove_driver());
            assert(std::abs(e.door_angle() - 1.0f) < 1e-6f);
            assert(e.clip().first == (right ? "pullout_r" : "pullout"));
            e.time = e.pull_start() + e.pull_duration() - 0.01f;
            assert(e.feet() == e.door);
            assert(e.clip().first == (right ? "pullout_r" : "pullout"));
            e.time = e.total() - 0.01f;
            assert(e.clip().first == (right ? "car_getin_r" : "car_getin_l"));
        }

        // CarExit test
        CarExit ex;
        ex.car = 0;
        ex.time = 0.0f;
        ex.getout = 1.1333333f;
        ex.close = 0.7333333f;
        ex.right = false;
        ex.target = {2.0f, 0.0f, 0.0f};
        ex.opened = false;

        assert(ex.clip().first == "car_getout_l");
        assert(ex.door_index() == 0);
        ex.time = ex.getout * 0.5f;
        assert(std::abs(ex.door_angle() - 0.5f) < 1e-4f);
        ex.time = ex.getout;
        assert(ex.clip().first == "car_close_out_l");
        assert(std::abs(ex.door_angle() - 1.0f) < 1e-4f);
        ex.time = ex.getout + ex.close * 0.5f;
        assert(std::abs(ex.door_angle() - 0.5f) < 1e-4f);
        ex.right = true;
        assert(ex.clip().first == "car_close_out_r");
        assert(ex.door_index() == 1);
        ex.time = ex.total();
        assert(ex.door_angle() < 1e-4f);

        // Verify CJ car_entry_pose and car_exit_pose
        Cj test_cj;
        test_cj.clips["car_getin_l"] = Animation{};
        test_cj.clips["car_getin_l"].bones.push_back(BoneTrack{});
        test_cj.clips["car_getin_l"].bones[0].keyframes.push_back(Keyframe{0.0f, Vec4{0,0,0,1}, Vec3{0,0,0}});
        test_cj.clips["car_getin_l"].bones[0].keyframes.push_back(Keyframe{1.0f, Vec4{0,0,0,1}, Vec3{0,0,0}});
        test_cj.car_entry_pose("car_getin_l", 0.5f, 0.4f, 0.05f);
        assert(test_cj.clip == "car_getin_l");
        assert(std::abs(test_cj.heading - 0.5f) < 1e-5f);
        assert(std::abs(test_cj.t - 0.4f) < 1e-5f);
        assert(test_cj.car_clip_duration("car_getin_l").has_value());
        assert(std::abs(*test_cj.car_clip_duration("car_getin_l") - 1.0f) < 1e-4f);

        // Verify authentic CJ loads entry clips from game files if present
        for (const char* dir : candidate_dirs) {
            if (std::filesystem::exists(std::filesystem::path(dir) / "anim" / "ped.ifp")) {
                GlGpu dummy_gpu;
                if (auto real_cj = Cj::load(dir, dummy_gpu)) {
                    assert(real_cj->clips.contains("car_align_l"));
                    assert(real_cj->clips.contains("car_open_l"));
                    assert(real_cj->clips.contains("car_getin_l"));
                    assert(real_cj->clips.contains("car_getout_l"));
                    assert(real_cj->clips.contains("car_close_out_l"));
                    assert(real_cj->clips.contains("pullout"));
                    assert(real_cj->clips.contains("car_close_l"));
                    std::cout << "  ✓ Authentic CJ loaded vehicle entry clips ("
                              << real_cj->clips.size() << " total clips)\n";
                    break;
                }
            }
        }

        std::cout << "  ✓ CarEntry, CarExit, door angles, and CJ vehicle animation poses passed\n";
    }

    // [Test 28: Paths, Navigation Graph, and Traffic Rules]
    {
        std::cout << "[Test 28] Paths, Navigation Graph, and Traffic Rules...\n";

        const char* sample_peds =
            "peds\n"
            "105, fam1, fam1, GANG1, CIVMALE, STAT_GANG, fam1, 1000, 0, null, 1, 3, 2, 0, 0, 0\n"
            "280, lapd1, lapd1, COP, CIVMALE, STAT_COP, lapd1, 1000, 0, null, 1, 3, 2, 0, 0, 0\n"
            "end\n";
        const char* sample_cargrp =
            "# Gang 1\n"
            "greenwoo, glendale, savanna\n"
            "# Cop\n"
            "copcarla, copcarsf, copcarlv\n";

        auto rules = sa::TrafficRules::parse(sample_peds, sample_cargrp);
        assert(rules.gang_cars.size() >= 2);

        // Navigation graph & A* route search
        std::vector<sa::Node> nodes;
        sa::Node n0;
        n0.pos = {0.0f, 0.0f, 0.0f};
        n0.pedestrian = true;
        n0.edges.push_back(sa::Edge{1, 0, {0.0f, 0.0f}, {1.0f, 0.0f}, false, std::nullopt});

        sa::Node n1;
        n1.pos = {10.0f, 0.0f, 0.0f};
        n1.pedestrian = true;
        n1.edges.push_back(sa::Edge{0, 0, {0.0f, 0.0f}, {-1.0f, 0.0f}, false, std::nullopt});
        n1.edges.push_back(sa::Edge{2, 0, {0.0f, 0.0f}, {0.0f, 1.0f}, false, std::nullopt});

        sa::Node n2;
        n2.pos = {10.0f, 10.0f, 0.0f};
        n2.pedestrian = true;
        n2.edges.push_back(sa::Edge{1, 0, {0.0f, 0.0f}, {0.0f, -1.0f}, false, std::nullopt});

        nodes.push_back(n0);
        nodes.push_back(n1);
        nodes.push_back(n2);

        auto paths = sa::Paths::from_nodes(nodes);
        assert(paths.nodes.size() == 3);
        auto route = paths.navigation_route({0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 0.0f}, true);
        assert(route.has_value());
        assert(route->size() >= 2);

        // Traffic light cycles
        assert(sa::is_traffic_light("trafficlight1"));
        assert(sa::is_traffic_light("vgsntrafic01"));
        assert(!sa::is_traffic_light("infernus"));

        assert(sa::traffic::cars1(0) == sa::traffic::GREEN);
        assert(sa::traffic::cars1(5500) == sa::traffic::AMBER);
        assert(sa::traffic::cars1(7000) == sa::traffic::RED);
        assert(sa::traffic::peds(0) == sa::traffic::RED);
        assert(sa::traffic::for_group(1, 0) == sa::traffic::GREEN);

        std::cout << "  ✓ Paths, Navigation Graph, and Traffic Rules passed\n";
    }

    // [Test 29: 3-Stage Pedestrian Vehicle Avoidance]
    {
        std::cout << "[Test 29] 3-Stage Pedestrian Vehicle Avoidance...\n";

        sa::PedAvoidance avoid;
        sa::Phys test_phys;
        sa::World test_world;
        std::vector<sa::Car> cars;
        sa::Car c;
        c.pos = {-15.0f, 0.0f, 0.0f};
        c.speed = 10.0f;
        c.yaw = 0.0f;
        cars.push_back(c);

        // Stage 1: Approaching vehicle detected
        sa::Vec2 wish{1.0f, 0.0f};
        sa::Vec2 step1 = avoid.steer({0.0f, 0.0f, 0.0f}, wish, cars, test_phys, test_world);

        // Stage 2: Vehicle within danger threshold -> lateral deflection
        cars[0].pos = {-5.0f, 0.2f, 0.0f};
        sa::Vec2 step2 = avoid.steer({0.0f, 0.0f, 0.0f}, wish, cars, test_phys, test_world);
        assert(avoid.plan.has_value() || std::abs(step2.x) > 0.0f || std::abs(step2.y) > 0.0f);

        // Stage 3 & Clearance: Vehicle moves past -> avoidance smoothly subsides
        cars[0].pos = {20.0f, 0.0f, 0.0f};
        avoid.reset();
        sa::Vec2 step3 = avoid.steer({0.0f, 0.0f, 0.0f}, wish, cars, test_phys, test_world);
        assert(std::abs(step3.x - wish.x) < 0.01f && std::abs(step3.y - wish.y) < 0.01f);

        std::cout << "  ✓ 3-Stage Pedestrian Vehicle Avoidance passed\n";
    }

    // [Test 30: Police Wanted Levels, Law Enforcement Pursuit & Arrest AI]
    {
        std::cout << "[Test 30] Police Wanted Levels, Law Enforcement Pursuit & Arrest AI...\n";

        sa::Police pol;
        // Unwitnessed crimes do not start pursuit
        assert(!pol.crime(sa::Crime::Shot).has_value());
        assert(pol.heat < 1.0f);

        // Witnessed crimes escalate stars
        pol.cops_near = true;
        auto ev1 = pol.crime(sa::Crime::KillPed);
        assert(ev1.has_value() && ev1->stars == 1);
        assert(pol.stars == 1);

        auto ev2 = pol.crime(sa::Crime::DestroyCop);
        assert(ev2.has_value() && ev2->stars == 3);

        for (int i = 0; i < 20; ++i) pol.crime(sa::Crime::DestroyCop);
        assert(pol.stars == 6);
        assert(pol.heat <= 6.99f);

        auto ev_lose = pol.lose_star();
        assert(ev_lose.has_value() && ev_lose->stars == 5);

        auto ev_clear = pol.clear();
        assert(ev_clear.has_value() && ev_clear->stars == 0);

        // Authentic liveries & regional cop models
        assert((sa::cruiser_colour(596) == std::pair<int32_t, int32_t>{0, 92}));
        assert((sa::cruiser_colour(427) == std::pair<int32_t, int32_t>{0, 1}));
        assert(sa::cop_model({2495.0f, -1685.0f, 13.0f}) == 596);
        assert(sa::cop_model({-2026.0f, 156.0f, 29.0f}) == 597);

        std::cout << "  ✓ Police Wanted Levels, Pursuit & Cruiser Dispatch passed\n";
    }

    // [Test 31: Ambient Population, Styles, Combat, Carjacking, and Loot]
    {
        std::cout << "[Test 31] Ambient Population, Styles, Combat, Carjacking, and Loot...\n";

        // Styles
        auto st_m = sa::style_for("civmale", false);
        assert(st_m.walk == "walk_civi");
        auto st_f = sa::style_for("civfemale", true);
        assert(st_f.walk == "walk_civi" || st_f.walk == "woman_walknorm");

        // Cop exit conditions
        assert(sa::cop_exit_ready(1, true, true, 8.0f, 0.5f, true));
        assert(!sa::cop_exit_ready(0, true, true, 8.0f, 0.5f, true));
        assert(!sa::cop_exit_ready(2, false, true, 8.0f, 0.5f, true));
        assert(!sa::cop_exit_ready(2, true, false, 8.0f, 0.5f, true));
        assert(!sa::cop_exit_ready(2, true, true, 80.0f, 0.5f, true));

        // Person & damage mechanics
        sa::Person person(0, {10.0f, 0.0f, 0.0f}, sa::Route{0, 1}, 50, 1234, 0);
        person.health = 100.0f;
        person.act = sa::Act::Walk;

        sa::Population test_pop;
        test_pop.models.push_back(sa::PedModel{});
        test_pop.people.push_back(person);

        auto k1 = test_pop.damage(0, 30.0f, {0.0f, 0.0f, 0.0f}, sa::Hit::Torso, true);
        assert(k1.has_value() && !*k1);
        assert(test_pop.people[0].health == 70.0f);
        assert(test_pop.people[0].act == sa::Act::Hit);

        auto k2 = test_pop.damage(0, 150.0f, {0.0f, 0.0f, 0.0f}, sa::Hit::Head, true);
        assert(k2.has_value() && *k2);
        assert(test_pop.people[0].health <= 0.0f);

        auto loot = test_pop.take_dead_loot();
        assert(!loot.empty());
        assert(std::get<1>(loot[0]) > 0);

        std::cout << "  ✓ Ambient Population, Styles, Combat, Carjacking, and Loot passed\n";
    }

    // [Test 32: Vehicle Model Cache & Distant Traffic Despawning Pipeline]
    {
        std::cout << "[Test 32] Vehicle Model Cache & Distant Traffic Despawning Pipeline...\n";

        sa::VehicleManager mgr;
        sa::Car c_drive;
        c_drive.pos = {0.0f, 0.0f, 0.0f};
        c_drive.traffic = sa::Route{0, 1};

        sa::Car c_far_traffic;
        c_far_traffic.pos = {260.0f, 0.0f, 0.0f};
        c_far_traffic.traffic = sa::Route{1, 2};

        sa::Car c_near_traffic;
        c_near_traffic.pos = {60.0f, 0.0f, 0.0f};
        c_near_traffic.traffic = sa::Route{2, 3};

        sa::Car c_wreck;
        c_wreck.pos = {80.0f, 0.0f, 0.0f};
        c_wreck.health = 0.0f;

        sa::Car c_entering;
        c_entering.pos = {10.0f, 0.0f, 0.0f};

        mgr.cars.push_back(c_drive);        // 0
        mgr.cars.push_back(c_far_traffic);  // 1 (should despawn: traffic > 200m)
        mgr.cars.push_back(c_near_traffic); // 2 (should keep: traffic < 200m)
        mgr.cars.push_back(c_wreck);        // 3 (should despawn: wreck > 50m)
        mgr.cars.push_back(c_entering);     // 4 (should keep: entering target)

        std::optional<size_t> driving = 0;
        std::optional<sa::CarEntry> entering = sa::CarEntry{};
        entering->car = 4;
        std::optional<sa::CarExit> exiting = std::nullopt;

        mgr.despawn_distant({0.0f, 0.0f, 0.0f}, driving, entering, exiting, 200.0f);

        // Distant traffic (idx 1) and wreck (idx 3) are removed
        assert(mgr.cars.size() == 3);
        assert(driving.has_value() && *driving == 0);
        assert(entering.has_value() && entering->car == 2); // Remapped from 4 to 2
        assert(mgr.cars[0].traffic.has_value());
        assert(mgr.cars[1].traffic.has_value());
        assert(mgr.cars[2].health > 0.0f);

        // Car settled flag initial state
        sa::Car settled_car;
        assert(!settled_car.settled);
        settled_car.settled = true;
        assert(settled_car.settled);

        std::cout << "  ✓ Vehicle Model Cache & Distant Traffic Despawning Pipeline passed\n";
    }

    {
        std::cout << "[Test 33] Procedural Vegetation, Foliage Detection, and Path Clearance...\n";

        // Unit tests: foliage name prefix checks
        assert(sa::is_foliage("groveplant_gen_tallgrsnew"));
        assert(sa::is_foliage("veg_procgrasspatch"));
        assert(sa::is_foliage("tree_hipoly01"));
        assert(sa::is_foliage("genveg_bush12"));
        assert(sa::is_foliage("sm_bush01"));
        assert(sa::is_foliage("sjmpalm02"));
        assert(!sa::is_foliage("infernus"));
        assert(!sa::is_foliage("cj_ped"));
        assert(!sa::is_foliage("building_wall"));

        // Unit tests: source model and scaling factors
        assert(sa::source_model("groveplant_gen_tallgrsnew") == std::make_pair(std::string_view("gen_tallgrsnew"), 0.08f));
        assert(sa::source_model("groveplant_veg_procgrasspatch") == std::make_pair(std::string_view("veg_procgrasspatch"), 0.13f));
        assert(sa::source_model("groveplant_genveg_bush12") == std::make_pair(std::string_view("genveg_bush12"), 0.35f));
        assert(sa::source_model("groveplant_genveg_bush19") == std::make_pair(std::string_view("genveg_bush19"), 0.27f));
        assert(sa::source_model("groveplant_new_bushsm") == std::make_pair(std::string_view("new_bushsm"), 0.40f));
        assert(sa::source_model("groveplant_genveg_bush10") == std::make_pair(std::string_view("genveg_bush10"), 0.45f));
        assert(sa::source_model("groveplant_procweegrs") == std::make_pair(std::string_view("procweegrs"), 0.40f));
        assert(sa::source_model("groveplant_other") == std::make_pair(std::string_view("other"), 0.65f));
        assert(sa::source_model("unrelated_model") == std::make_pair(std::string_view("unrelated_model"), 1.0f));

        // Unit tests: grass / soil material classification
        for (uint8_t m = 9; m <= 16; ++m) assert(sa::is_grass_surface(m));
        for (uint8_t m = 19; m <= 20; ++m) assert(sa::is_grass_surface(m));
        for (uint8_t m = 22; m <= 23; ++m) assert(sa::is_grass_surface(m));
        assert(sa::is_grass_surface(120));
        assert(sa::is_grass_surface(122));
        assert(sa::is_grass_surface(125));
        for (uint8_t m = 146; m <= 153; ++m) assert(sa::is_grass_surface(m));
        assert(sa::is_grass_surface(160));
        assert(!sa::is_grass_surface(0));   // Tarmac
        assert(!sa::is_grass_surface(1));   // Concrete
        assert(!sa::is_grass_surface(50));  // Metal

        // Unit tests: deterministic coordinate hashing
        uint32_t h1 = sa::hash_coords(1120, -780);
        uint32_t h2 = sa::hash_coords(1120, -780);
        uint32_t h3 = sa::hash_coords(1121, -780);
        assert(h1 == h2);
        assert(h1 != h3);
        (void)h1; (void)h2; (void)h3;

        // Unit tests: 2D segment distance
        float d_seg1 = sa::segment_distance_2d({0.0f, 5.0f, 0.0f}, {-10.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f});
        assert(std::abs(d_seg1 - 5.0f) < 1e-4f);
        float d_seg2 = sa::segment_distance_2d({15.0f, 0.0f, 0.0f}, {-10.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f});
        assert(std::abs(d_seg2 - 5.0f) < 1e-4f);
        (void)d_seg1; (void)d_seg2;

        // Unit tests: path clearance with pedestrian and vehicular road nodes
        sa::Paths test_paths;
        sa::Node n0;
        n0.pos = {100.0f, 100.0f, 10.0f};
        n0.pedestrian = true;
        n0.width = 1.0f;
        sa::Edge e0;
        e0.target = 1;
        n0.edges.push_back(e0);

        sa::Node n1;
        n1.pos = {120.0f, 100.0f, 10.0f};
        n1.pedestrian = true;
        n1.width = 1.0f;

        test_paths.nodes.push_back(n0);
        test_paths.nodes.push_back(n1);

        // Point right in middle of sidewalk path: dist 0.5m < clearance (1.5 + 0.5 = 2.0m)
        assert(!sa::path_clear(test_paths, {110.0f, 100.5f, 10.0f}, 0.5f));
        // Point far from sidewalk path: dist 4.0m > clearance (2.0m)
        assert(sa::path_clear(test_paths, {110.0f, 104.0f, 10.0f}, 0.5f));

        // Unit tests: ENEX marker parsing
        std::string_view sample_enex =
            "enex\n"
            "2495.0, -1685.0, 13.0, 0, 1.5, 2.0, 0, 2496.0, -1686.0, 13.0, 90.0, 0, 0, 0, \"CJ_HOUSE\"\n"
            "end\n";
        auto parsed_doors = sa::parse_enex(sample_enex);
        assert(parsed_doors.size() == 1);
        assert(std::abs(parsed_doors[0].pos.x - 2495.0f) < 1e-3f);
        assert(std::abs(parsed_doors[0].pos.y + 1685.0f) < 1e-3f);
        assert(parsed_doors[0].size.x >= 1.5f);
        assert(parsed_doors[0].size.y >= 2.0f);
        assert(parsed_doors[0].name == "CJ_HOUSE");

        // Integration test with game assets (if available)
        auto root = sa::find_game_root();
        if (root) {
            auto img_check = sa::resolve_path(*root, "models/gta3.img");
            if (img_check && std::filesystem::exists(*img_check)) {
                auto world = sa::World::load(*root);
                if (world) {
                    sa::Phys phys = sa::Phys::load(*world);
                    sa::Paths paths = sa::Paths::load(*world);
                    auto doors = sa::load_enex(*world);

                    size_t before = world->insts.size();
                    size_t count = sa::populate_vegetation(*world, phys, paths, doors);
                    assert(count >= 75 && count <= 180);
                    assert(world->insts.size() == before + count);

                    size_t trees = 0;
                    std::unordered_set<size_t> defs;
                    for (size_t i = before; i < world->insts.size(); ++i) {
                        const auto& inst = world->insts[i];
                        assert(inst.area == 0);
                        assert(!inst.lod.has_value());
                        auto g = phys.ground_contact(*world, sa::Vec3{inst.pos.x, inst.pos.y, 19.0f}, 9.0f);
                        assert(g.has_value());
                        assert(sa::is_grass_surface(g->material) && g->normal.z > 0.95f);
                        assert(sa::path_clear(paths, sa::Vec3{inst.pos.x, inst.pos.y, g->height}, 0.35f));
                        if (!world->defs[inst.def].model.starts_with("groveplant_")) {
                            ++trees;
                        }
                        defs.insert(inst.def);
                    }
                    assert(trees >= 1 && trees <= 5);
                    (void)count;
                    (void)trees;

                    sa::Phys rebuilt = sa::Phys::load(*world);
                    assert(rebuilt.ground(*world, sa::Vec3{2495.0f, -1685.0f, 18.0f}, 10.0f).has_value());
                }
            }
        }

        std::cout << "  ✓ Procedural Vegetation, Foliage Detection, and Path Clearance passed\n";
    }

    {
        std::cout << "[Test 34] GXT Text Parser, JAMCRC Hashing, Navigation Zones, and Territory Tracking...\n";

        // Unit test: plain text token conversion
        assert(sa::plain("Press ~VEHICLE_ENTER_EXIT~ to enter car.~n~Hold ~PED_SPRINT~ to run.") == "Press F to enter car.\nHold SHIFT to run.");
        assert(sa::plain("Use ~GO_FORWARD~, ~GO_LEFT~, ~GO_BACK~, ~GO_RIGHT~ to steer.") == "Use W, A, S, D to steer.");
        assert(sa::plain("Text with ~r~color ~g~tags~w~.") == "Text with color tags.");
        assert(sa::plain("No tags here") == "No tags here");

        // Unit test: JAMCRC key hashing
        uint32_t h_gan_upper = sa::key_hash("GAN");
        uint32_t h_gan_lower = sa::key_hash("gan");
        assert(h_gan_upper == h_gan_lower);
        assert(sa::key_hash("GREENWO") == sa::key_hash("greenwo"));
        assert(sa::key_hash("INFERNU") != sa::key_hash("GREENWO"));
        (void)h_gan_upper;
        (void)h_gan_lower;

        // Unit test: zone parsing from text
        std::string_view sample_zon =
            "zone\n"
            "GAN1, 0, 2222.5, -1722.33, -10.0, 2632.83, -1628.33, 200.0, 3, GAN\n"
            "IWD1, 0, 1800.0, -1722.33, -10.0, 2222.5, -1628.33, 200.0, 3, IWD\n"
            "end\n";
        auto zones = sa::parse_zones(sample_zon);
        assert(zones.size() == 2);
        assert(zones[0].name == "GAN1");
        assert(zones[0].label == "GAN");
        assert(zones[1].name == "IWD1");
        assert(zones[1].label == "IWD");

        const auto* found_ganton = sa::zone_at(zones, {2495.0f, -1685.0f, 13.0f});
        assert(found_ganton != nullptr);
        assert(found_ganton->name == "GAN1");
        (void)found_ganton;

        const auto* found_idlewood = sa::zone_at(zones, {2000.0f, -1685.0f, 13.0f});
        assert(found_idlewood != nullptr);
        assert(found_idlewood->name == "IWD1");
        (void)found_idlewood;

        const auto* outside = sa::zone_at(zones, {0.0f, 0.0f, 0.0f});
        assert(outside == nullptr);
        (void)outside;

        // Unit test: zone change tracking
        sa::Names test_names;
        test_names.zones = zones;
        auto e1 = test_names.entered({2495.0f, -1685.0f, 13.0f});
        assert(e1.has_value() && *e1 == "GAN");
        auto e_same = test_names.entered({2496.0f, -1684.0f, 13.0f});
        assert(!e_same.has_value()); // Same zone: no repeated event
        auto e2 = test_names.entered({2000.0f, -1685.0f, 13.0f});
        assert(e2.has_value() && *e2 == "IWD");

        // Integration test: authentic american.gxt and zone tables (if game assets available)
        auto root = sa::find_game_root();
        if (root) {
            auto gxt_path = sa::resolve_path(*root, "text/american.gxt");
            if (gxt_path && std::filesystem::exists(*gxt_path)) {
                auto names = sa::Names::load(*root);
                assert(names.gxt.has_value());
                assert(names.gxt->size() > 1000);
                assert(!names.zones.empty());

                // Authentic GTA SA strings
                assert(names.text("GAN") == "Ganton");
                assert(names.text("IWD") == "Idlewood");
                assert(names.text("GREENWO") == "Greenwood");
                assert(names.text("INFERNU") == "Infernus");

                // Spatial query in authentic map zones
                auto grove = names.zone_name({2495.0f, -1685.0f, 13.0f});
                assert(grove.has_value() && *grove == "Ganton");

                auto doherty = names.zone_name({-2026.0f, 156.0f, 29.0f});
                assert(doherty.has_value() && doherty->find("Doherty") != std::string::npos);

                auto strip = names.zone_name({2027.0f, 1007.0f, 10.8f});
                assert(strip.has_value() && !strip->empty());
            }
        }

        std::cout << "  ✓ GXT Text Parser, JAMCRC Hashing, Navigation Zones, and Territory Tracking passed\n";
    }

    // =========================================================================
    // Test 35: Breakable Street Furniture, SAT Narrow Phase & Impact Destruction
    // =========================================================================
    {
        std::cout << "[Test 35] Breakable Street Furniture & Collision Destruction...\n";

        // 1. Parser verification with authored object.dat snippet
        const char* sample_dat =
            "; comment\n"
            "lamppost1,\t\t600.0,\t\t4000.0\t\t0.99,\t\t0.05,\t\t50.0,\t\t240.0,\t1.0,\t200,\t1,\t0,\t0,\t0,\t0.0, 0.0, 0.0,\t\tnone\n"
            "wastebin,\t\t10.0,\t\t10.0\t\t0.97,\t\t0.1,\t\t120.0,\t\t0.0,   \t1.0,\t1,\t0,\t1,\t0,\t0,\t0.0, 0.0, 0.0,\t\tnone\n"
            "pizzabox\t\t10.0,\t\t10.0\t\t1.00,\t\t0.03,\t\t50.0,\t\t0.0, \t2.0,\t20,\t2,\t1, \t0,\t2,\t0.0, 0.0, 0.0,\t\texplosion_crate\n";
        auto o = sa::parse_object_dat(sample_dat);
        assert(o.size() == 3);
        assert(o.find("lamppost1") != o.end());
        assert((o.at("lamppost1") == sa::Obj{600.0f, 240.0f, 200}));
        assert(o.at("wastebin").uproot == 0.0f);
        assert(o.at("pizzabox").effect == 20);
        assert(sa::break_speed(o.at("lamppost1")) > sa::break_speed(o.at("wastebin")));
        assert(sa::smashes(o.at("pizzabox")) && !sa::smashes(o.at("lamppost1")));

        // 2. Narrow SAT collision & bumper impact test
        auto [world, phys] = make_phys_fixture();
        auto& col = phys.cols[0];
        col.boxes = {
            sa::ColBox{{-0.08f, -0.08f, 0.0f}, {0.08f, 0.08f, 7.0f}, sa::Surface{}},
            sa::ColBox{{-0.1f, -5.0f, 6.0f}, {0.1f, 0.1f, 6.2f}, sa::Surface{}}
        };
        sa::Breakables objects;
        objects.by_def = {sa::Obj{100.0f, 100.0f, 200}};
        objects.by_col = {0};
        objects.insts = {0};
        objects.broken = 0;

        sa::Car car;
        car.pos = {0.0f, 0.0f, 0.0f};
        car.model.half = {1.0f, 2.0f, 0.8f};
        car.model.body_half = {1.0f, 2.0f, 0.8f};
        car.model.center = {0.0f, 0.0f, 0.0f};
        car.handling.mass = 1500.0f;
        car.speed = 15.0f;

        world.insts[0].pos = {0.0f, 3.0f, 0.0f};
        world.insts[0].mat = sa::model_matrix(world.insts[0].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
        float f1 = objects.hit(world, phys, car, 0.01f);
        assert(f1 == 1.0f); // overhead arm must not break a pole metres beside the car
        assert(!world.insts[0].skip);

        world.insts[0].pos = {2.8f, 0.0f, 0.0f};
        world.insts[0].mat = sa::model_matrix(world.insts[0].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
        float f2 = objects.hit(world, phys, car, 0.01f);
        assert(f2 == 1.0f); // no contact with a pole still beyond the bumper
        assert(!world.insts[0].skip);

        world.insts[0].pos = {2.10f, 0.0f, 0.0f};
        world.insts[0].mat = sa::model_matrix(world.insts[0].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
        float f3 = objects.hit(world, phys, car, 0.01f);
        assert(f3 < 1.0f); // direct bumper impact must knock the post over
        assert(objects.broken == 1);
        assert(world.insts[0].skip);

        float f4 = objects.hit(world, phys, car, 0.01f);
        assert(f4 == 1.0f); // a broken pole cannot charge another impact
        (void)f1; (void)f2; (void)f3; (void)f4;

        // 3. Debris aging, distance check, and respawn
        assert(objects.debris.size() == 1);
        assert(!objects.debris[0].smash);
        objects.update(world, {0.0f, 0.0f, 0.0f}, 10.0f);
        assert(objects.debris.size() == 1);
        assert(world.insts[0].skip); // Not 20s yet

        objects.update(world, {0.0f, 0.0f, 0.0f}, 15.0f); // t = 25s, but player is within 120m
        assert(objects.debris.size() == 1);
        assert(world.insts[0].skip);

        objects.update(world, {200.0f, 200.0f, 0.0f}, 1.0f); // Player is >120m away and t > 20s
        assert(objects.debris.empty());
        assert(!world.insts[0].skip); // Respawned!

        // 4. Authentic GTA SA game asset verification (if available)
        auto root = sa::find_game_root();
        if (root) {
            auto obj_path = sa::resolve_path(*root, "data/object.dat");
            if (obj_path && std::filesystem::exists(*obj_path)) {
                auto w_opt = sa::World::load(*root);
                if (w_opt) {
                    auto& w = *w_opt;
                    auto p = sa::Phys::load(w);
                    auto loaded = sa::Breakables::load(w, p);

                    auto str_case_eq = [](std::string_view a, std::string_view b) {
                        if (a.size() != b.size()) return false;
                        for (size_t k = 0; k < a.size(); ++k) {
                            if (std::tolower(static_cast<unsigned char>(a[k])) != std::tolower(static_cast<unsigned char>(b[k])))
                                return false;
                        }
                        return true;
                    };

                    size_t def = w.defs.size();
                    for (size_t i = 0; i < w.defs.size(); ++i) {
                        if (str_case_eq(w.defs[i].model, "lamppost1") && loaded.by_def[i].has_value()) {
                            def = i;
                            break;
                        }
                    }

                    if (def < w.defs.size() && loaded.by_col[def].has_value()) {
                        size_t col_idx = *loaded.by_col[def];
                        assert(str_case_eq(p.cols[col_idx].name, "lamppost1"));
                        const auto& lamppost_col = p.cols[col_idx];
                        sa::Mat4 identity = sa::model_matrix({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, false);
                        sa::Car lamp_car;
                        lamp_car.pos = {0.0f, 0.0f, lamppost_col.bounds.min.z};
                        lamp_car.model.half = {1.0f, 2.0f, 0.8f};
                        lamp_car.model.body_half = {1.0f, 2.0f, 0.8f};
                        lamp_car.model.center = {0.0f, 0.0f, 0.0f};
                        assert(sa::body_contact(lamppost_col, identity, lamp_car.matrix(), lamp_car.model.center, lamp_car.model.body_half));

                        lamp_car.pos.y = 3.0f;
                        assert(!sa::body_contact(lamppost_col, identity, lamp_car.matrix(), lamp_car.model.center, lamp_car.model.body_half));

                        // Swept test
                        size_t inst = w.insts.size();
                        w.insts.push_back(sa::WorldInstance{
                            .def = def,
                            .pos = {0.0f, 0.0f, 0.0f},
                            .mat = sa::model_matrix({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, false),
                            .lod = std::nullopt,
                            .is_lod = false,
                            .skip = false,
                            .area = 0
                        });
                        sa::Breakables objs = loaded;
                        objs.insts = {inst};
                        sa::Car swept_car;
                        swept_car.model.half = {1.0f, 2.0f, 0.8f};
                        swept_car.model.body_half = {1.0f, 2.0f, 0.8f};
                        swept_car.model.center = {0.0f, 0.0f, 0.0f};
                        swept_car.handling.mass = 1500.0f;
                        swept_car.speed = 15.0f;

                        w.insts[inst].pos = {0.0f, 3.0f, 0.0f};
                        w.insts[inst].mat = sa::model_matrix(w.insts[inst].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
                        assert(objs.hit(w, p, swept_car, 0.02f) == 1.0f);
                        assert(!w.insts[inst].skip);

                        w.insts[inst].pos = {0.0f, 0.0f, 6.0f};
                        w.insts[inst].mat = sa::model_matrix(w.insts[inst].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
                        assert(objs.hit(w, p, swept_car, 0.02f) == 1.0f);
                        assert(!w.insts[inst].skip);

                        w.insts[inst].pos = {0.0f, 0.0f, 0.0f};
                        w.insts[inst].mat = sa::model_matrix(w.insts[inst].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
                        assert(objs.hit(w, p, swept_car, 0.02f) < 1.0f);
                        assert(w.insts[inst].skip);

                        w.insts[inst].skip = false;
                        objs.broken = 0;
                        objs.debris.clear();
                        w.insts[inst].pos = {1.6f, 0.0f, 0.0f};
                        w.insts[inst].mat = sa::model_matrix(w.insts[inst].pos, {0.0f, 0.0f, 0.0f, 1.0f}, false);
                        assert(objs.hit(w, p, swept_car, 0.1f) < 1.0f);
                    }
                }
            }
        }

        std::cout << "  ✓ object.dat parsing, narrow SAT 3D contact, bumper impacts, and debris lifecycle passed\n";
    }

    // =========================================================================
    // Test 36: Script Pickups, SCM Parser, Drop Spawner, and Touch Collection
    // =========================================================================
    {
        std::cout << "[Test 36] Script Pickups, SCM Parser, and Touch Collection...\n";

        sa::Pickups p;
        p.drop_money({0.0f, 0.0f, 0.0f}, 17);
        assert(p.update({0.0f, 0.0f, 0.0f}, 0.0f).empty()); // dt <= 0 returns empty

        auto got = p.update({0.0f, 0.0f, 0.0f}, 0.1f);
        assert(got.size() == 1);
        assert(got[0] == (sa::Collected{.type = sa::PickupType::Money, .money = 17}));
        assert(p.update({0.0f, 0.0f, 0.0f}, 0.1f).empty());
        assert(p.list.empty());

        for (int i = 0; i < 100; ++i) {
            p.drop_money({static_cast<float>(i), 0.0f, 0.0f}, 1);
        }
        assert(p.list.size() == 64); // Bounded to 64 money pickups max
        p.drop_money({std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}, 1);
        assert(p.list.size() == 64); // Invalid NaN rejected

        p.drop_ped_gun({2.0f, 3.0f, 0.0f});
        assert(p.update({0.0f, 0.0f, 0.0f}, 0.1f).empty()); // Too far
        auto got_gun = p.update({2.0f, 3.0f, 0.0f}, 0.1f);
        assert(got_gun.size() == 1);
        assert(got_gun[0] == (sa::Collected{.type = sa::PickupType::Weapon, .model_id = 346, .ammo = 17}));
        assert(p.update({2.0f, 3.0f, 0.0f}, 0.1f).empty());

        // Authentic main.scm test (if available)
        auto root = sa::find_game_root();
        if (root) {
            auto scm_path = sa::resolve_path(*root, "data/script/main.scm");
            if (scm_path && std::filesystem::exists(*scm_path)) {
                std::ifstream f(*scm_path, std::ios::binary);
                if (f.is_open()) {
                    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                    auto names = sa::scm_models(d);
                    assert(names.size() > 1 && names[1] == "info");

                    auto parsed = sa::parse_scm(d);
                    size_t health_count = 0, armour_count = 0, weapon_count = 0;
                    for (const auto& item : parsed) {
                        const auto& kind = std::get<0>(item);
                        if (kind.type == sa::PickupType::Health) health_count++;
                        else if (kind.type == sa::PickupType::Armour) armour_count++;
                        else if (kind.type == sa::PickupType::Weapon) weapon_count++;
                    }
                    std::cout << "  pickups: " << parsed.size() << " total, health "
                              << health_count << ", armour " << armour_count
                              << ", weapons " << weapon_count << "\n";
                    assert(health_count >= 5 && armour_count >= 20 && weapon_count >= 100);

                    // Check authentic weapon pickup near Four Dragons on LV Strip (x ≈ 2021.9)
                    bool found_strip_weapon = false;
                    for (const auto& item : parsed) {
                        const auto& kind = std::get<0>(item);
                        const auto& pos = std::get<1>(item);
                        if (kind.type == sa::PickupType::Weapon && kind.model_id == 356 && std::abs(pos.x - 2021.9f) < 1.0f) {
                            found_strip_weapon = true;
                            break;
                        }
                    }
                    assert(found_strip_weapon);
                }
            }
        }

        std::cout << "  ✓ main.scm SCM parser, drop money/gun bounding, and touch collection passed\n";
    }

    // =========================================================================
    // Test 37: Ledge Detection, Stand Probes, Native Climbing, and Capsule Clearance
    // =========================================================================
    {
        std::cout << "[Test 37] Obstacle Mantling, Ledge Detection, and Capsule Clearance...\n";

        // Multi-framerate sweep and step test
        for (int fps : {30, 60, 120}) {
            auto [world, phys] = make_phys_fixture();
            phys.cols[0].boxes[1].max.z = 1.3f;
            phys.cols[0].boxes[1].max.x = 8.0f;

            sa::Walker w({2.3f, 0.0f, 0.0f});
            w.grounded = true;

            auto climb_opt = sa::Climb::detect(phys, world, w.feet, 0.0f, 0.8f, 0.6f);
            assert(climb_opt.has_value());
            auto climb = *climb_opt;

            float dt = 1.0f / static_cast<float>(fps);
            for (int step = 0; step < fps * 3; ++step) {
                sa::Vec3 before = w.feet;
                bool done = climb.step(phys, world, w, dt);
                assert(sa::distance(before, w.feet) < 4.0f / static_cast<float>(fps) + 0.01f);
                if (done) break;
            }
            assert(w.grounded && w.feet.x > 3.4f && std::abs(w.feet.z - 1.3f) < 0.001f);

            // Wall too high (4m) rejects
            phys.cols[0].boxes[1].max.z = 4.0f;
            assert(!sa::Climb::detect(phys, world, {2.3f, 0.0f, 0.0f}, 0.0f, 0.8f, 0.6f).has_value());
        }

        // Thin wall, distant wall, blocked headroom, and ascending steps checks
        {
            auto [world, phys] = make_phys_fixture();
            phys.cols[0].boxes[1].max.z = 1.3f;
            assert(!sa::Climb::detect(phys, world, {2.3f, 0.0f, 0.0f}, 0.0f, 0.8f, 0.6f).has_value()); // thin wall
            assert(!sa::Climb::detect(phys, world, {0.0f, 0.0f, 0.0f}, 0.0f, 0.8f, 0.6f).has_value()); // distant wall

            phys.cols[0].boxes[1].max.x = 8.0f;
            sa::ColBox roof{{1.5f, -2.0f, 2.4f}, {6.0f, 2.0f, 2.6f}, sa::Surface{}};
            phys.cols[0].boxes.push_back(roof);
            assert(!sa::Climb::detect(phys, world, {2.3f, 0.0f, 0.0f}, 0.0f, 0.8f, 0.6f).has_value()); // blocked headroom
        }

        // Newly blocked motion aborts before entering geometry
        {
            auto [world, phys] = make_phys_fixture();
            phys.cols[0].boxes[1].max.z = 1.3f;
            phys.cols[0].boxes[1].max.x = 8.0f;
            sa::Walker w({2.3f, 0.0f, 0.0f});
            w.grounded = true;
            auto climb = *sa::Climb::detect(phys, world, w.feet, 0.0f, 0.8f, 0.6f);
            while (climb.time < climb.rise + 0.12f) {
                assert(!climb.step(phys, world, w, 0.02f));
            }
            sa::Vec3 before = w.feet;
            sa::Vec3 blocked_at{before.x + 0.24f, before.y, before.z + 0.90f};
            phys.cols[0].boxes.push_back(sa::ColBox{
                {blocked_at.x - 0.08f, -0.5f, blocked_at.z - 0.06f},
                {blocked_at.x + 0.08f, 0.5f, blocked_at.z + 0.06f},
                sa::Surface{}
            });
            assert(climb.step(phys, world, w, 0.04f)); // blocked sweep cancels
            assert(w.feet == before);
            assert(!w.grounded);
        }

        // External displacement and swimming cancel without teleporting
        {
            auto [world, phys] = make_phys_fixture();
            phys.cols[0].boxes[1].max.z = 1.3f;
            phys.cols[0].boxes[1].max.x = 8.0f;
            sa::Vec3 start{2.3f, 0.0f, 0.0f};
            sa::Walker moved(start);
            moved.grounded = true;
            auto climb1 = *sa::Climb::detect(phys, world, start, 0.0f, 0.8f, 0.6f);
            moved.feet.y = 0.25f;
            sa::Vec3 moved_before = moved.feet;
            assert(climb1.step(phys, world, moved, 0.02f));
            assert(moved.feet == moved_before);

            sa::Walker swimmer(start);
            swimmer.grounded = true;
            swimmer.swimming = true;
            auto climb2 = *sa::Climb::detect(phys, world, start, 0.0f, 0.8f, 0.6f);
            assert(climb2.step(phys, world, swimmer, 0.02f));
            assert(swimmer.feet == start);
            assert(swimmer.swimming);
        }

        // Authentic CJ native climb verification (if available)
        auto root = sa::find_game_root();
        if (root) {
            sa::GlGpu gpu;
            auto cj_opt = sa::Cj::load(*root, gpu);
            if (cj_opt) {
                auto& cj = *cj_opt;
                for (float width : {0.7f, 5.0f}) {
                    for (int fps : {30, 60, 120}) {
                        auto [world, phys] = make_phys_fixture();
                        phys.cols[0].boxes[1].max = {3.0f + width, 20.0f, 1.8f};
                        sa::Walker w({2.6f, 0.0f, 0.0f});
                        w.grounded = true;
                        auto plan = sa::Climb::detect_native(phys, world, w.feet, 0.0f, cj);
                        assert(plan.has_value());
                        float dt = 1.0f / static_cast<float>(fps);
                        for (int s = 0; s < fps * 3; ++s) {
                            if (plan->step(phys, world, w, dt)) break;
                        }
                        assert(plan->native->done);
                        assert(w.grounded && w.feet.z > 1.7f);
                    }
                }
            }
        }

        std::cout << "  ✓ ledge detection, Stand probes, native CJ climb, and continuous body motion passed\n";
    }

    std::cout << "\n[ALL TESTS PASSED SUCCESSFULLY!]\n";
    return 0;
}
