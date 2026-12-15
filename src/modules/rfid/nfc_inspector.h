#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

void nfcInspector();

// NFC-A public metadata only. See tests/nfc_inspector/README.md for the
// Iceman and NXP references. These hints do not establish authenticity.
namespace nfc_inspector {
struct Tag {
    uint8_t uid[10] = {};
    uint8_t uidSize = 0;
    uint16_t atqa = 0;
    uint8_t sak = 0;
    uint8_t version[8] = {};
    uint8_t cc[4] = {};
    bool hasVersion = false;
    bool hasCC = false;
    bool type2Candidate() const {
        return uidSize == 7 && sak == 0 && atqa == 0x0044;
    }
    // Final SAK, not ATQA. A mapped 4-byte ID can retain the double-size ATQA.
    // Compatible implementations including MIFARE Plus can share these SAKs.
    unsigned classicBlocks() const {
        switch (sak) {
            case 0x18: return 256;
            case 0x08: return 64;
            case 0x09: return 20;
            default: return 0;
        }
    }
    unsigned pageCount() const { return (type2Candidate() || classicBlocks()) ? 3 : 2; }
    bool mapped() const { return hasCC && cc[0] == 0xe1 && (cc[1] >> 4) == 1 && cc[2] != 0; }
    unsigned areaBytes() const { return mapped() ? 8u * cc[2] : 0; }
};

// PN532 normal response frame, excluding the leading I2C status byte.
// Validate the complete frame before trusting its UID length or version.
inline bool validFrame(const uint8_t *p, size_t count, uint8_t response) {
    if (!p || count < 9 || p[0] || p[1] || p[2] != 0xff) return false;
    size_t len = p[3];
    if (len < 2 || len + 7 > count || uint8_t(len + p[4]) || p[5] != 0xd5 || p[6] != response)
        return false;
    uint8_t sum = 0;
    for (size_t i = 5; i <= 5 + len; ++i) sum += p[i];
    return !sum && p[6 + len] == 0;
}

inline bool parseSelection(Tag &tag, const uint8_t *p, size_t count) {
    tag = Tag{};
    if (!validFrame(p, count, 0x4b) || p[3] < 8 || p[7] != 1 || p[8] != 1) return false;
    const unsigned size = p[12];
    if ((size != 4 && size != 7 && size != 10) || p[3] < 8 + size) return false;
    tag.atqa = (uint16_t(p[9]) << 8) | p[10];
    tag.sak = p[11];
    tag.uidSize = size;
    memcpy(tag.uid, p + 13, size);
    return true;
}

inline bool parsePages(Tag &tag, const uint8_t *p, size_t count) {
    if (!tag.type2Candidate() || !validFrame(p, count, 0x41) || p[3] != 19 || p[7]) return false;
    // Pages 0-3. Ensure the UID in the manufacturer pages belongs to this selection.
    if (memcmp(tag.uid, p + 8, 3) || memcmp(tag.uid + 3, p + 12, 4)) return false;
    memcpy(tag.cc, p + 20, 4);
    tag.hasCC = true;
    return true;
}

inline bool parseVersion(Tag &tag, const uint8_t *p, size_t count) {
    if (!tag.type2Candidate() || !validFrame(p, count, 0x41) || p[3] != 11 || p[7]) return false;
    memcpy(tag.version, p + 8, 8);
    tag.hasVersion = true;
    return true;
}

struct Model {
    const char *name;
    unsigned userBytes;
};

inline Model identify(const Tag &tag) {
    const uint8_t *v = tag.version;
    if (tag.type2Candidate() && tag.hasVersion && tag.uid[0] == 4 && v[0] == 0 && v[1] == 4 &&
        v[4] == 1 && v[5] == 0 && v[7] == 3) {
        if (v[2] == 4) {
            if (v[3] == 1 && v[6] == 0x0e) return {"NTAG212", 128};
            if ((v[3] == 1 || v[3] == 2) && v[6] == 0x0b) return {"NTAG210", 48};
            if (v[3] == 2 && v[6] == 0x0f) return {"NTAG213", 144};
            if (v[3] == 2 && v[6] == 0x11) return {"NTAG215", 504};
            if (v[3] == 2 && v[6] == 0x13) return {"NTAG216", 888};
            if (v[3] == 4 && v[6] == 0x0f) return {"NTAG213F", 144};
            if (v[3] == 4 && v[6] == 0x13) return {"NTAG216F", 888};
        }
        if (v[2] == 3 && (v[3] == 1 || v[3] == 2)) {
            if (v[6] == 0x0b) return {"Ultralight EV1", 48};
            if (v[6] == 0x0e) return {"Ultralight EV1", 128};
        }
    }
    if (tag.sak & 0x20) return {"ISO-DEP", 0};
    if (tag.sak & 0x40) return {"NFC-DEP", 0};
    if (tag.sak == 0x18) return {"MIFARE Classic 4K", 0};
    if (tag.sak == 0x08) return {"MIFARE Classic 1K", 0};
    if (tag.sak == 0x09) return {"MIFARE Mini", 0};
    if (tag.type2Candidate()) return {tag.mapped() ? "NFC Type 2" : "Possible Type 2", 0};
    return {"NFC-A", 0};
}

inline const char *manufacturer(const Tag &tag) {
    if (tag.uidSize == 4) return tag.uid[0] == 0x08 ? "Random ID" : "Not encoded";
    if (tag.uidSize != 7 && tag.uidSize != 10) return "Unknown";
    switch (tag.uid[0]) {
        case 0x01: return "Motorola";
        case 0x02: return "STMicroelectronics";
        case 0x03: return "Hitachi";
        case 0x04: return "NXP";
        case 0x05: return "Infineon";
        case 0x07: return "Texas Instruments";
        case 0x08: return "Fujitsu";
        case 0x0e: return "Samsung";
        case 0x11: return "EM Microelectronic";
        case 0x12: return "WISeKey";
        default: return "Unknown";
    }
}
} // namespace nfc_inspector
