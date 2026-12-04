// SPDX-License-Identifier: GPL-3.0-or-later
// Tests for platform/LayerOrder.h: parsing LayerManagerControl dumps, and putting on / taking off against
// tests/fake_lmc.sh. Also built as C++98.
//   layer-tests <path to fake_lmc.sh> <scratch dir>
#include "platform/LayerOrder.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

static int g_fail = 0;
#define CHECK(c)                                                        \
    do {                                                                \
        if (!(c)) {                                                     \
            fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            g_fail++;                                                   \
        }                                                               \
    } while (0)

static std::string g_dir, g_lmc;
static void Put(const std::string& name, const std::string& text) {
    std::ofstream f((g_dir + "/" + name).c_str());
    f << text;
}
static std::string Get(const std::string& name) {
    std::ifstream f((g_dir + "/" + name).c_str());
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
static void Reset(const char* order) {
    std::string cmd = "rm -f '" + g_dir + "'/*";
    if (system(cmd.c_str()) != 0)
        fprintf(stderr, "rm failed\n");
    Put("order", order);
}
static std::vector<unsigned> V(unsigned a, unsigned b = 0, unsigned c = 0) {
    std::vector<unsigned> v(1, a);
    if (b)
        v.push_back(b);
    if (c)
        v.push_back(c);
    return v;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: layer-tests <fake_lmc.sh> <scratch dir>\n");
        return 2;
    }
    g_lmc = argv[1];
    g_dir = argv[2];
    setenv("FAKE_LMC", g_dir.c_str(), 1);
    bool ok = false;

    // ---- parsing: lines as the head unit's LayerManagerControl prints them
    std::vector<unsigned> o = layer::ParseOrder(
        "- type:                 2 (software 2d)\n- surface render order: 256(0x100), \n- on screen:  x\n", ok);
    CHECK(ok && o == V(256));
    o = layer::ParseOrder("- surface render order: \n- on screen:", ok);
    CHECK(ok && o.empty());
    o = layer::ParseOrder("- surface render order: 1290(0x50a), 1281(0x501), 256(0x100), ", ok);
    CHECK(ok && o == V(1290, 1281, 256));
    o = layer::ParseOrder("LayerManagerService returned: invalid arguments provided\n", ok);
    CHECK(!ok && o.empty());
    CHECK(layer::Format(V(1290, 256)) == "0x50a,0x100");
    CHECK(layer::OnTop(V(256), 1290) == V(1290, 256));
    CHECK(layer::OnTop(V(256, 1290), 1290) == V(1290, 256));
    CHECK(layer::Without(V(1281, 1290, 256), 1290) == V(1281, 256));
    CHECK(layer::Field("- visibility:         0\n- pixel format: 7\n", "visibility:") == "0");
    CHECK(layer::Field("- destination region: x=0, y=0, w=1120, h=424\n", "destination region:") ==
          "x=0, y=0, w=1120, h=424");
    CHECK(layer::Field("nothing", "visibility:").empty());

    std::string what;
    const char* L = g_lmc.c_str();
    // ---- the surface does not exist yet
    Reset("256");
    CHECK(!layer::PutOn(L, 1290, 160, 56, 1120, 424, what));
    CHECK(what == "surface not there yet");
    CHECK(Get("order") == "256");

    // ---- it is there: regions, visibility 1, ours first
    Put("surf_1290", "vis 0\n");
    CHECK(layer::PutOn(L, 1290, 160, 56, 1120, 424, what));
    CHECK(Get("order") == "1290 256 ");
    CHECK(Get("surf_1290").find("vis 1") != std::string::npos);
    CHECK(Get("surf_1290").find("dst 160 56 1120 424") != std::string::npos);
    CHECK(Get("surf_1290").find("src 0 0 1120 424") != std::string::npos);
    CHECK(what.find("visibility 1") == 0);
    CHECK(what.find("x=160, y=56, w=1120, h=424") != std::string::npos);
    printf("put on: %s\n", what.c_str());

    // ---- again while already first: the order is not written again
    Put("calls", "");
    CHECK(layer::PutOn(L, 1290, 160, 56, 1120, 424, what));
    CHECK(Get("calls").find("set layer") == std::string::npos);

    // ---- iDrive moved us behind its own surface: first again, its surface kept
    Put("order", "256 1290");
    CHECK(layer::PutOn(L, 1290, 160, 56, 1120, 424, what));
    CHECK(Get("order") == "1290 256 ");

    // ---- take off: hidden, the rest of the order as it was
    CHECK(layer::TakeOff(L, 1290, what));
    CHECK(Get("order") == "256 ");
    CHECK(Get("surf_1290").find("vis 0") != std::string::npos);
    printf("take off: %s\n", what.c_str());
    CHECK(layer::TakeOff(L, 1290, what)); // not on it: fine, nothing written
    CHECK(what.find("not on layer") == 0);
    Put("order", "1281 1290 256");
    CHECK(layer::TakeOff(L, 1290, what));
    CHECK(Get("order") == "1281 256 ");

    // ---- LayerManager does not take the order: reported, not believed
    Reset("256");
    Put("surf_1290", "vis 0\n");
    Put("refuse", "");
    CHECK(!layer::PutOn(L, 1290, 160, 56, 1120, 424, what));
    CHECK(what.find("NOT TAKEN") != std::string::npos);
    Put("order", "1290 256");
    CHECK(!layer::TakeOff(L, 1290, what));
    CHECK(what.find("COULD NOT") == 0);

    // ---- layer not readable: nothing written
    Reset("256");
    Put("surf_1290", "vis 0\n");
    Put("nolayer", "");
    Put("calls", "");
    CHECK(!layer::PutOn(L, 1290, 160, 56, 1120, 424, what));
    CHECK(!layer::TakeOff(L, 1290, what));
    CHECK(Get("calls").find("set layer") == std::string::npos);

    // ---- panel size from iDrive's surface 256
    Reset("256");
    int pw = 1, ph = 2;
    CHECK(!layer::PanelSize(L, pw, ph) && pw == 1 && ph == 2); // no surface 256: untouched
    Put("surf_256", "orig 1280 480\n");
    CHECK(layer::PanelSize(L, pw, ph) && pw == 1280 && ph == 480);
    Put("surf_256", "orig 12 4\n");
    CHECK(!layer::PanelSize(L, pw, ph) && pw == 1280 && ph == 480); // nonsense: untouched
    CHECK(!layer::PanelSize("/nonexistent/LayerManagerControl", pw, ph));

    // ---- no LayerManagerControl at all
    CHECK(layer::Run("/nonexistent/LayerManagerControl", layer::Args("get", "layer", "0x80000000"), &what) == -1);
    CHECK(!layer::TakeOff("/nonexistent/LayerManagerControl", 1290, what));

    printf("%s (%d failures)\n", g_fail ? "LAYER TESTS FAILED" : "layer tests passed", g_fail);
    return g_fail ? 1 : 0;
}
