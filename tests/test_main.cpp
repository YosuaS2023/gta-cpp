#include "sa/math.hpp"
#include "sa/rw.hpp"
#include "sa/txd.hpp"
#include "sa/img.hpp"
#include "sa/dat.hpp"
#include <iostream>
#include <cassert>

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

    std::cout << "\n[ALL TESTS PASSED SUCCESSFULLY!]\n";
    return 0;
}
