#pragma once
#include "nfc_inspector.h"
#include <stdio.h>

namespace classic_inspector {
using nfc_inspector::Tag;

// Keep only the four access-condition codes. No key, UID or raw trailer is
// part of a snapshot, including the optional readable bytes in a trailer.
enum class State : uint8_t { Unchecked, Read, NoAccess, Invalid, Error };
struct Sector {
    State state = State::Unchecked;
    uint8_t code[4] = {};
};
struct Snapshot {
    uint8_t count = 0;
    Sector sectors[40] = {};
    unsigned checked() const {
        unsigned n = 0;
        for (unsigned i = 0; i < count; ++i) n += sectors[i].state == State::Read;
        return n;
    }
};
inline uint8_t sectorCount(const Tag &t) {
    const unsigned blocks = t.classicBlocks();
    return blocks == 256 ? 40 : blocks / 4;
}
inline unsigned firstBlock(unsigned sector) {
    return sector < 32 ? 4 * sector : 128 + (sector - 32) * 16;
}
inline unsigned trailer(unsigned sector) { return firstBlock(sector + 1) - 1; }
inline bool sameCard(const Tag &a, const Tag &b) {
    return (a.uidSize == 4 || a.uidSize == 7) && a.uidSize == b.uidSize && a.classicBlocks() &&
           a.sak == b.sak && a.atqa == b.atqa && !memcmp(a.uid, b.uid, a.uidSize);
}
inline void wipe(void *ptr, size_t n) {
    volatile uint8_t *p = static_cast<volatile uint8_t *>(ptr);
    while (n--) *p++ = 0;
}
struct UserKey {
    uint8_t data[6] = {};
    ~UserKey() { wipe(data, sizeof(data)); }
    UserKey() = default;
    UserKey(const UserKey &) = delete;
    UserKey &operator=(const UserKey &) = delete;
    bool parse(const char *s, size_t n) {
        if (n != 12) return false;
        for (size_t i = 0; i < n; ++i) {
            char c = s[i];
            unsigned v;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
            else return false;
            if (i & 1) data[i / 2] |= v;
            else data[i / 2] = v << 4;
        }
        return true;
    }
};

// NXP MF1S70YYX/V1, section 8.7. Validate all three complementary
// nibbles before interpreting any access condition.
inline Sector decode(const uint8_t *bits) {
    Sector out;
    const unsigned c1 = bits[1] >> 4, c2 = bits[2] & 15, c3 = bits[2] >> 4;
    if ((c1 ^ (bits[0] & 15)) != 15 || (c2 ^ (bits[0] >> 4)) != 15 ||
        (c3 ^ (bits[1] & 15)) != 15) {
        out.state = State::Invalid;
        return out;
    }
    out.state = State::Read;
    for (unsigned i = 0; i < 4; ++i)
        out.code[i] = (((c1 >> i) & 1) << 2) | (((c2 >> i) & 1) << 1) | ((c3 >> i) & 1);
    return out;
}
inline const char *status(State s) {
    switch (s) {
        case State::Read: return "Read";
        case State::NoAccess: return "No access";
        case State::Invalid: return "Invalid bits";
        case State::Error: return "Read error";
        default: return "Unchecked";
    }
}
enum Right : uint8_t { None, A, B, Either };
inline const char *rightName(Right r) {
    const char *names[] = {"-", "A", "B", "A/B"};
    return names[r];
}
struct Rights { Right read, write; };
inline Rights permissions(const Sector &s, unsigned group, bool manufacturer = false) {
    if (s.state != State::Read || group > 3) return {None, None};
    // Last group describes access-condition bytes only, never key material.
    static const Rights access[] = {
        {A,None}, {A,A}, {A,None}, {Either,B}, {Either,None}, {Either,B}, {Either,None}, {Either,None}
    };
    static const Rights data[] = {
        {Either,Either}, {Either,None}, {Either,None}, {B,B},
        {Either,B}, {B,None}, {Either,B}, {None,None}
    };
    if (group == 3) return access[s.code[3]];
    Rights r = data[s.code[group]];
    // When Key B is readable as data it cannot be used for authentication.
    if (access[s.code[3]].read == A) {
        r.read = Right(r.read & A);
        r.write = Right(r.write & A);
    }
    if (manufacturer) r.write = None;
    return r;
}
inline const char *difference(const Snapshot &current, const Snapshot &prior, unsigned sector) {
    if (!prior.count) return "No prior card";
    if (sector >= prior.count) return "New sector";
    const Sector &a = current.sectors[sector], &b = prior.sectors[sector];
    if (a.state != State::Read || b.state != State::Read) return "Not compared";
    return memcmp(a.code, b.code, sizeof(a.code)) ? "Changed" : "Same";
}
inline void groupName(char *buf, size_t n, unsigned sector, unsigned group) {
    const unsigned first = firstBlock(sector);
    if (group == 3) snprintf(buf, n, "ACL %u", trailer(sector));
    else if (sector < 32) snprintf(buf, n, "%u", first + group);
    else snprintf(buf, n, "%u-%u", first + group * 5, first + group * 5 + 4);
}

template <class Sink>
bool report(const Snapshot &map, const Snapshot &prior, Sink emit) {
    if (!emit("sector,status,blocks,read,write,vs_previous\n")) return false;
    for (unsigned i = 0; i < map.count; ++i) {
        const Sector &s = map.sectors[i];
        const bool known = s.state == State::Read;
        for (unsigned g = 0; g < (known ? 4u : 1u); ++g) {
            char label[16] = {}, line[96];
            if (known) groupName(label, sizeof(label), i, g);
            const Rights r = permissions(s, g, i == 0 && g == 0);
            snprintf(line, sizeof(line), "%u,%s,%s,%s,%s,%s\n", i, status(s.state), label,
                     known ? rightName(r.read) : "", known ? rightName(r.write) : "", difference(map, prior, i));
            if (!emit(line)) return false;
        }
    }
    return true;
}

enum class Result { Done, Cancelled, WrongCard, Missing, Error };
Result readSector(const Tag &expected, unsigned index, bool useB, UserKey &key, Sector &out);
void view(const Tag &tag, Snapshot &map, const Snapshot &prior);
} // namespace classic_inspector
