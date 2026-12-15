#include "../../src/modules/rfid/nfc_inspector.h"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace nfc_inspector;
using Bytes = std::vector<uint8_t>;

// Synthetic PN532 response with normal frame checksums. No real card dumps.
Bytes frame(Bytes data) {
    const auto len = uint8_t(data.size());
    Bytes out = {0, 0, 0xff, len, uint8_t(-len)};
    uint8_t dcs = 0;
    for (auto v : data) {
        out.push_back(v);
        dcs -= v;
    }
    out.push_back(dcs);
    out.push_back(0);
    return out;
}

Tag sticker() {
    auto packet = frame({0xd5,0x4b,1,1,0,0x44,0,7,4,1,2,3,4,5,6});
    Tag t;
    assert(parseSelection(t, packet.data(), packet.size()));
    assert(t.type2Candidate() && t.uid[6] == 6 && t.uidSize == 7);
    assert(!strcmp(manufacturer(t),"NXP"));
    return t;
}

int main() {
    Tag t = sticker();
    assert(!identify(t).userBytes && !t.mapped());
    const struct { uint8_t family, variant, size; const char *name; unsigned capacity; } cases[] = {
        {4,1,0x0b,"NTAG210",48}, {4,1,0x0e,"NTAG212",128},
        {4,2,0x0f,"NTAG213",144}, {4,2,0x11,"NTAG215",504}, {4,2,0x13,"NTAG216",888},
        {4,4,0x0f,"NTAG213F",144}, {4,4,0x13,"NTAG216F",888},
        {3,1,0x0b,"Ultralight EV1",48}, {3,2,0x0e,"Ultralight EV1",128}
    };
    for (auto c : cases) {
        auto a = frame({0xd5,0x41,0,0,4,c.family,c.variant,1,0,c.size,3});
        assert(parseVersion(t, a.data(), a.size()));
        assert(identify(t).userBytes == c.capacity && !strcmp(identify(t).name,c.name));
    }

    auto cc = frame({0xd5,0x41,0,4,1,2,0x8f,3,4,5,6,0x04,0,0,0,0xe1,0x10,0x3e,0x0f});
    auto ver = frame({0xd5,0x41,0,0,4,4,2,1,0,0x11,3});
    assert(parsePages(t,cc.data(),cc.size()) && parseVersion(t,ver.data(),ver.size()));
    assert(t.mapped() && t.areaBytes()==496 && identify(t).userBytes==504);
    assert(t.cc[3]==0x0f);
    t.cc[0]=0;
    assert(!t.mapped() && !t.areaBytes());
    t.uid[1]=0x99;
    assert(!parsePages(t,cc.data(),cc.size()));
    t.uid[0]=0x02;
    assert(!identify(t).userBytes && !strcmp(manufacturer(t),"STMicroelectronics"));

    t=sticker();
    auto future = frame({0xd5,0x41,0,0,4,4,2,1,1,0x0f,3});
    assert(parseVersion(t,future.data(),future.size()) && !identify(t).userBytes);
    auto denied = frame({0xd5,0x41,1});
    assert(!parseVersion(t,denied.data(),denied.size()));
    auto classic = frame({0xd5,0x4b,1,1,0,4,8,4,4,1,2,3});
    assert(parseSelection(t,classic.data(),classic.size()));
    assert(!strcmp(identify(t).name,"MIFARE Classic 1K") && !strcmp(manufacturer(t),"Not encoded"));
    assert(t.classicBlocks()==64 && t.pageCount()==3);
    assert(!parseVersion(t,ver.data(),ver.size()) && !parsePages(t,cc.data(),cc.size()));
    assert(!t.hasVersion && !t.hasCC);
    t.uid[0]=0x08;
    assert(!strcmp(manufacturer(t),"Random ID"));
    const Bytes classic4k[] = {
        frame({0xd5,0x4b,1,1,0,2,0x18,4,0x11,1,2,3}),
        frame({0xd5,0x4b,1,1,0,0x42,0x18,7,4,1,2,3,4,5,6}),
        frame({0xd5,0x4b,1,1,0,0x42,0x18,4,0x08,1,2,3})
    };
    for (const auto &f : classic4k) {
        assert(parseSelection(t,f.data(),f.size()));
        assert(!strcmp(identify(t).name,"MIFARE Classic 4K"));
        assert(t.pageCount()==3 && t.classicBlocks()==256 && !identify(t).userBytes);
        assert(!t.type2Candidate() && !parsePages(t,cc.data(),cc.size()));
        assert(!parseVersion(t,ver.data(),ver.size()));
    }
    t.sak=0x38; // A combined ISO-DEP response cannot establish the Classic layout.
    assert(!t.classicBlocks() && t.pageCount()==2 && !strcmp(identify(t).name,"ISO-DEP"));
    t.sak=9;
    assert(t.classicBlocks()==20 && !strcmp(identify(t).name,"MIFARE Mini"));
    auto dep = frame({0xd5,0x4b,1,1,0,0x84,0x20,10,5,1,2,3,4,5,6,7,8,9,2,0});
    assert(parseSelection(t,dep.data(),dep.size()));
    assert(!strcmp(identify(t).name,"ISO-DEP") && t.uid[9]==9 && !t.type2Candidate());
    for (size_t len=0;len<dep.size();++len) assert(!parseSelection(t,dep.data(),len));
    for (size_t i=0;i<dep.size();++i) {
        Bytes broken=dep;
        broken[i]^=1;
        assert(!parseSelection(t,broken.data(),broken.size()));
    }
    for (int n=0;n<256;n++) {
        auto malformed = frame({0xd5,0x4b,1,1,0,0x44,0,uint8_t(n),4,1,2});
        assert(!parseSelection(t,malformed.data(),malformed.size()));
    }
    assert(!parseSelection(t,nullptr,0));
    std::puts("PASS: Classic 4K, 1K, Mini, nine Type 2 profiles, memory, UIDs and malformed frames.");
}
