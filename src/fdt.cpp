#include "vm.hpp"
#include <arpa/inet.h>
#include <cstring>

namespace minnow {
// Flattened device tree v17. Keep the cell widths and the bus map in sync.
class Tree {
    std::vector<u8> body, strings;
    static void word(std::vector<u8> &out, u32 n) {
        n = htonl(n);
        const auto *p = reinterpret_cast<const u8 *>(&n);
        out.insert(out.end(), p, p + 4);
    }
    void align() {
        while (body.size() % 4)
            body.push_back(0);
    }
    void prop(const char *name, u32 size) {
        word(body, 3);
        word(body, size);
        word(body, strings.size());
        strings.insert(strings.end(), name, name + std::strlen(name) + 1);
    }

  public:
    void node(const char *name) {
        word(body, 1);
        body.insert(body.end(), name, name + std::strlen(name) + 1);
        align();
    }
    void end() { word(body, 2); }
    void text(const char *name, const std::string &s) {
        prop(name, s.size() + 1);
        body.insert(body.end(), s.begin(), s.end());
        body.push_back(0);
        align();
    }
    void cells(const char *name, std::initializer_list<u32> values = {}) {
        prop(name, values.size() * 4);
        for (auto v : values)
            word(body, v);
    }
    std::vector<u8> finish() {
        word(body, 9);
        std::vector<u8> out;
        const u32 names = 56 + body.size();
        for (u32 v : std::array<u32, 10>{0xd00dfeed, u32(names + strings.size()), 56, names, 40, 17,
                                         16, 0, u32(strings.size()), u32(body.size())})
            word(out, v);
        out.resize(56); // empty reservation map
        out.insert(out.end(), body.begin(), body.end());
        out.insert(out.end(), strings.begin(), strings.end());
        return out;
    }
};

std::vector<u8> make_dtb(u32 ram, const std::string &args) {
    Tree t;
    t.node("");
    t.cells("#address-cells", {1});
    t.cells("#size-cells", {1});
    t.text("model", "MinnowVM");
    t.text("compatible", "minnow,rv32");
    t.node("chosen");
    t.text("bootargs", args);
    t.text("stdout-path", "/soc/serial@10000000");
    t.end();
    t.node("memory@80000000");
    t.text("device_type", "memory");
    t.cells("reg", {base, ram});
    t.end();
    t.node("cpus");
    t.cells("#address-cells", {1});
    t.cells("#size-cells", {0});
    t.cells("timebase-frequency", {frequency});
    t.node("cpu@0");
    t.text("device_type", "cpu");
    t.cells("reg", {0});
    t.text("status", "okay");
    t.text("compatible", "riscv");
    t.text("riscv,isa", "rv32ima");
    t.text("mmu-type", "riscv,none");
    t.cells("clock-frequency", {frequency});
    t.node("interrupt-controller");
    t.cells("#interrupt-cells", {1});
    t.cells("interrupt-controller");
    t.text("compatible", "riscv,cpu-intc");
    t.cells("phandle", {1});
    t.end();
    t.end();
    t.end();
    t.node("soc");
    t.cells("#address-cells", {1});
    t.cells("#size-cells", {1});
    t.text("compatible", "simple-bus");
    t.cells("ranges");
    t.node("clint@2000000");
    t.text("compatible", "riscv,clint0");
    t.cells("reg", {clint, 0x10000});
    t.cells("interrupts-extended", {1, 3, 1, 7});
    t.end();
    t.node("serial@10000000");
    t.text("compatible", "ns16550a");
    t.cells("reg", {uart, 0x100});
    t.cells("clock-frequency", {3686400});
    t.cells("current-speed", {115200});
    t.end();
    t.node("power@100000");
    t.text("compatible", "syscon");
    t.cells("reg", {0x100000, 4});
    t.cells("phandle", {2});
    t.end();
    t.node("poweroff");
    t.text("compatible", "syscon-poweroff");
    t.cells("regmap", {2});
    t.cells("offset", {0});
    t.cells("value", {0x5555});
    t.end();
    t.end();
    t.end();
    return t.finish();
}
} // namespace minnow
