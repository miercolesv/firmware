#include "../../src/modules/rfid/classic_inspector.h"
#include <cassert>
#include <string>

using namespace classic_inspector;
int main() {
    Tag t;
    t.sak = 0x18;
    assert(sectorCount(t) == 40);
    t.sak = 8;
    assert(sectorCount(t) == 16);
    t.sak = 9;
    assert(sectorCount(t) == 5);
    assert(trailer(0) == 3 && trailer(31) == 127 && trailer(32) == 143 && trailer(39) == 255);
    char range[16];
    groupName(range, sizeof(range), 32, 0);
    assert(!strcmp(range, "128-132"));
    groupName(range, sizeof(range), 39, 2);
    assert(!strcmp(range, "250-254"));
    groupName(range, sizeof(range), 39, 3);
    assert(!strcmp(range, "ACL 255"));

    UserKey k;
    assert(!k.parse("", 0) && !k.parse("0123456789Ag", 12));
    assert(k.parse("123456789abC", 12) && k.data[0] == 0x12 && k.data[5] == 0xbc);
    const uint8_t delivery[] = {0xff, 0x07, 0x80};
    Sector config = decode(delivery);
    assert(config.state == State::Read && config.code[3] == 1);
    assert(permissions(config, 0, true).write == None);
    assert(permissions(config, 1).read == A && permissions(config, 1).write == A);
    const Right read[] = {Either,Either,Either,B,Either,B,Either,None};
    const Right write[] = {Either,None,None,B,B,None,B,None};
    const Right readAcl[] = {A,A,A,Either,Either,Either,Either,Either};
    const Right writeAcl[] = {None,A,None,B,None,B,None,None};
    for (unsigned v = 0; v < 4096; ++v) {
        unsigned x = v >> 8, y = (v >> 4) & 15, z = v & 15;
        uint8_t bits[] = {uint8_t(~(y*16+x)), uint8_t(x*16+15-z), uint8_t(z*16+y)};
        Sector s = decode(bits);
        assert(s.state == State::Read);
        for (unsigned g = 0; g < 4; ++g) {
            unsigned c = ((x>>g)&1)*4 + ((y>>g)&1)*2 + ((z>>g)&1);
            assert(s.code[g] == c);
            Rights r = permissions(s, g);
            unsigned mask = readAcl[s.code[3]];
            if (g == 3) assert(r.read == readAcl[c] && r.write == writeAcl[c]);
            else assert(r.read == (read[c] & mask) && r.write == (write[c] & mask));
        }
        for (unsigned i = 0; i < 24; ++i) {
            bits[i/8] ^= 1 << (i%8);
            assert(decode(bits).state == State::Invalid);
            bits[i/8] ^= 1 << (i%8);
        }
    }
    Snapshot map, prior;
    map.count = 40;
    map.sectors[39] = config;
    assert(!strcmp(difference(map, prior, 39), "No prior card"));
    prior = map;
    assert(!strcmp(difference(map, prior, 39), "Same"));
    assert(!strcmp(difference(map, prior, 0), "Not compared"));
    prior.sectors[39].code[1] = 3;
    assert(!strcmp(difference(map, prior, 39), "Changed"));
    std::string csv;
    assert(report(map, prior, [&](const char *s){ csv += s; return true; }));
    assert(csv.find("39,Read,250-254,A,A,Changed") != std::string::npos);
    assert(csv.find("39,Read,ACL 255,A,A,Changed") != std::string::npos);
    assert(csv.find("38,Unchecked,,,,Not compared") != std::string::npos);
    int lines = 0;
    assert(!report(map, prior, [&](const char *){ return ++lines < 5; }) && lines == 5);
    puts("PASS: 4096 access configurations, 98304 bit flips, geometry, rights, comparison and CSV.");
}
