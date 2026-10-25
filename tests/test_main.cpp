#include "sa/math.hpp"
#include "sa/rw.hpp"
#include "sa/txd.hpp"
#include "sa/img.hpp"
#include "sa/dat.hpp"
#include "sa/col.hpp"
#include "sa/surface.hpp"
#include "sa/phys.hpp"
#include "sa/world.hpp"
#include <iostream>
#include <cassert>
#include <cstring>
#include <cmath>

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

int main() {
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

    std::cout << "\n[ALL TESTS PASSED SUCCESSFULLY!]\n";
    return 0;
}
