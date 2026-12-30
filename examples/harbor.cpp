// Build the demo firmware without requiring a cross toolchain. These helpers
// emit ordinary little-endian RV32 instructions, not host-side I/O shortcuts.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using word = uint32_t;
std::vector<word> code;
std::map<std::string, int> labels;
std::map<int, std::string> fixups;
void label(std::string name) { labels[name] = code.size(); }
void lui(word rd, word addr) { code.push_back((addr & ~4095u) | (rd << 7) | 0x37); }
void add(word rd, word rs, word val) { code.push_back(val << 20 | rs << 15 | rd << 7 | 0x13); }
void load(word rd, word base, word off = 0, word size = 2) {
    code.push_back(off << 20 | base << 15 | size << 12 | rd << 7 | 3);
}
void store(word rs, word base, word off = 0, word size = 2) {
    code.push_back((off >> 5) << 25 | rs << 20 | base << 15 | size << 12 | (off & 31) << 7 | 0x23);
}
void branch(word a, word b, std::string to, bool ne = false) {
    fixups[code.size()] = to;
    code.push_back(b << 20 | a << 15 | word(ne) << 12 | 0x63);
}
void print(std::string s) {
    for (char c : s) {
        add(7, 0, c);
        store(7, 1, 0, 0);
    }
}
int main() {
    lui(1, 0x10000000);  // UART
    lui(2, 0x10001000);  // disk
    lui(3, 0x10002000);  // virtual switch
    lui(14, 0x10003000); // optional portable data disk
    lui(4, 0x0200c000);  // mtime + 8
    lui(5, 0x02004000);  // mtimecmp
    lui(12, 0x18000);
    add(6, 0, 128);
    code.push_back(0x30431073); // csrw mie,x6 (wake WFI)
    print("Harbor / RV32IMA\r\n");
    load(8, 2);
    branch(8, 0, "ready");
    // The demo owns the first word of its data disk.
    add(7, 0, 1);
    store(7, 2, 8);
    load(9, 2, 512);
    add(9, 9, 1);
    store(9, 2, 512);
    add(7, 0, 2);
    store(7, 2, 8);
    print("Data disk online\r\n");
    label("ready");
    load(8, 14);
    branch(8, 0, "prompt");
    print("Volume: ? read, + increment demo counter\r\n");
    label("prompt");
    print("Type to echo, # boot count (low digit), @ broadcast, ! halt\r\n> ");
    label("read");
    load(7, 3, 8);
    branch(7, 0, "console");
    print("[network] ping\r\n");
    store(0, 3, 8);
    label("console");
    load(7, 1, 5, 4);
    code.push_back(0x0013f393); // andi x7,x7,1
    branch(7, 0, "idle");
    load(6, 1, 0, 4);
    add(7, 0, '!');
    branch(6, 7, "halt");
    add(7, 0, '@');
    branch(6, 7, "ping");
    add(7, 0, '#');
    branch(6, 7, "boots");
    add(7, 0, '?');
    branch(6, 7, "volume");
    add(7, 0, '+');
    branch(6, 7, "volume");
    store(6, 1, 0, 0);
    branch(0, 0, "read");
    label("volume");
    load(8, 14);
    branch(8, 0, "nodisk");
    add(7, 0, 1);
    store(7, 14, 8);
    load(7, 14, 8);
    branch(7, 0, "nodisk", true);
    load(15, 14, 512);
    add(7, 0, '?');
    branch(6, 7, "value");
    add(15, 15, 1);
    store(15, 14, 512);
    for (word cmd : {2, 3}) {
        add(7, 0, cmd);
        store(7, 14, 8);
        load(7, 14, 8);
        branch(7, 0, "nodisk", true);
    }
    label("value");
    print("volume=");
    add(7, 0, 10);
    code.push_back(0x0277f333); // remu x6,x15,x7
    add(6, 6, '0');
    store(6, 1, 0, 0);
    branch(0, 0, "read");
    label("nodisk");
    print("volume unavailable");
    branch(0, 0, "read");
    label("boots");
    add(7, 0, 10);
    code.push_back(0x0274f333); // remu x6,x9,x7
    add(6, 6, '0');
    store(6, 1, 0, 0);
    branch(0, 0, "read");
    label("ping");
    add(7, 0, 1);
    store(7, 3, 512, 0);
    store(7, 3, 4);
    branch(0, 0, "read");
    label("idle");
    load(6, 4, -8u);
    load(7, 4, -4u);
    code.push_back(0x00c30533); // add x10,x6,x12
    code.push_back(0x006536b3); // sltu x13,x10,x6
    code.push_back(0x00d383b3); // add x7,x7,x13
    store(10, 5);
    store(7, 5, 4);
    code.push_back(0x10500073);
    branch(0, 0, "read");
    label("halt");
    print("Power off\r\n");
    lui(8, 0x100000);
    lui(7, 0x5000);
    add(7, 7, 0x555);
    store(7, 8);
    for (auto [at, name] : fixups) {
        int rel = (labels.at(name) - at) * 4;
        assert(rel >= -4096 && rel < 4096);
        word d = rel;
        code[at] |=
            (d >> 12 & 1) << 31 | (d >> 5 & 63) << 25 | (d >> 1 & 15) << 8 | (d >> 11 & 1) << 7;
    }
    return std::fwrite(code.data(), 4, code.size(), stdout) != code.size();
}
