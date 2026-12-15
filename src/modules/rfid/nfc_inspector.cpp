#include "core/display.h"
#if defined(T_EMBED_1101)
#include "PN532.h"
#include "classic_inspector.h"
#include "nfc_inspector.h"

// Adafruit's authentication helper uses this shared buffer for its request.
extern uint8_t pn532_packetbuffer[];

namespace {
using namespace nfc_inspector;

enum class Scan { Found, Empty, Cancelled, Error };

// The default scan reads only public metadata. Deep Scan is a separate,
// user-initiated read of one Classic sector's access conditions.
struct InspectorReader {
    Adafruit_PN532 nfc;
    bool cancelled = false;

    explicit InspectorReader(TwoWire *wire) : nfc(PN532_IRQ, PN532_RF_REST, wire) {
        nfc.i2c_dev->setExternalWire(true);
    }
    ~InspectorReader() {
        nfc.reset(); // end the field and abort any outstanding passive poll
        // The Bruce Adafruit fork allocates this wrapper but has no destructor.
        delete nfc.i2c_dev;
        nfc.i2c_dev = nullptr;
    }
    InspectorReader(const InspectorReader &) = delete;
    InspectorReader &operator=(const InspectorReader &) = delete;

    bool stop() {
        if (returnToMenu || check(EscPress)) cancelled = true;
        return cancelled;
    }

    bool ready(uint32_t limit) {
        const uint32_t start = millis();
        do {
            if (stop()) return false;
            // Same ready-byte polling as Read tag. An interrupt alone is not
            // a reliable indication that the I2C response is available.
            uint8_t status = 0;
            if (nfc.i2c_dev->read(&status, 1) && status == PN532_I2C_READY) return true;
            delay(8);
        } while (millis() - start < limit);
        return false;
    }

    template <size_t N>
    Scan command(uint8_t (&request)[N], uint8_t *frame, size_t count, uint32_t limit) {
        if (stop()) return Scan::Cancelled;
        nfc.writecommand(request, N);
        delay(1);
        if (!ready(250) || !nfc.readack()) return cancelled ? Scan::Cancelled : Scan::Error;
        delay(1);
        if (!ready(limit)) return cancelled ? Scan::Cancelled : Scan::Error;
        uint8_t raw[57] = {};
        const bool ok = count < sizeof(raw) && nfc.i2c_dev->read(raw, count + 1) && raw[0] == PN532_I2C_READY;
        if (ok) memcpy(frame, raw + 1, count);
        classic_inspector::wipe(raw, sizeof(raw));
        return ok ? Scan::Found : Scan::Error;
    }

    Scan configure() {
        if (stop()) return Scan::Cancelled;
        if (!nfc.begin() || !nfc.getFirmwareVersion()) return Scan::Error;
        // Limit each selection so we can start a fresh poll on an empty
        // response. Consume RFConfiguration's reply before sending selection.
        uint8_t retries[] = {PN532_COMMAND_RFCONFIGURATION, 0x05, 0xff, 0x01, 0x02};
        uint8_t reply[9] = {};
        Scan result = command(retries, reply, sizeof(reply), 500);
        if (result != Scan::Found) return result;
        return validFrame(reply, sizeof(reply), 0x33) ? Scan::Found : Scan::Error;
    }

    Scan poll(Tag &tag, uint32_t limit, bool selectionOnly) {
        uint8_t select[] = {PN532_COMMAND_INLISTPASSIVETARGET, 1, PN532_MIFARE_ISO14443A};
        uint8_t frame[56] = {};
        Scan result = command(select, frame, sizeof(frame), limit);
        if (result != Scan::Found) return result;
        if (validFrame(frame, sizeof(frame), 0x4b) && frame[3] == 3 && !frame[7]) return Scan::Empty;
        if (!parseSelection(tag, frame, sizeof(frame))) return Scan::Error;

        if (!selectionOnly && tag.type2Candidate()) {
            uint8_t pages[] = {PN532_COMMAND_INDATAEXCHANGE, 1, 0x30, 0};
            if (command(pages, frame, 26, 350) == Scan::Found) parsePages(tag, frame, 26);
            if (tag.uid[0] == 4 && !cancelled) {
                uint8_t version[] = {PN532_COMMAND_INDATAEXCHANGE, 1, 0x60};
                if (command(version, frame, 18, 350) == Scan::Found) parseVersion(tag, frame, 18);
            }
        }
        return cancelled ? Scan::Cancelled : Scan::Found;
    }

    Scan inspect(Tag &tag, bool selectionOnly = false) {
        Scan result = configure();
        const uint32_t start = millis();
        bool recovered = false;
        for (;;) {
            if (stop()) return Scan::Cancelled;
            if (result == Scan::Error) {
                // Reset once to clear any outstanding command or stale frame.
                if (recovered) return Scan::Error;
                recovered = true;
                result = configure();
            }
            if (result == Scan::Cancelled || result == Scan::Error) return result;
            const uint32_t elapsed = millis() - start;
            if (elapsed >= 15000) return result == Scan::Empty ? Scan::Empty : Scan::Error;
            const uint32_t left = 15000 - elapsed;
            if (result == Scan::Empty && left < 150) return Scan::Empty;
            result = poll(tag, left < 1000 ? left : 1000, selectionOnly);
            if (result == Scan::Found || result == Scan::Cancelled) return result;
            if (result == Scan::Empty) delay(25);
        }
    }
};

Scan scanOnce(Tag &tag) {
    I2CLease bus = i2cLeaseBus(I2CBusId::Sys);
    if (!bus) return Scan::Error;
    bus.setClock(100000);
    bus.setTimeOut(50);
    InspectorReader reader(bus.wire());
    return reader.inspect(tag);
}

String hexBytes(const uint8_t *p, unsigned size, bool spaces = true) {
    static const char digits[] = "0123456789ABCDEF";
    String result;
    result.reserve(size * 3);
    for (unsigned i = 0; i < size; ++i) {
        if (spaces && i) result += ' ';
        result += digits[p[i] >> 4];
        result += digits[p[i] & 15];
    }
    return result;
}

void textAt(const String &value, int x, int y, int size = 1) {
    tft.setTextSize(size);
    tft.drawString(value, x, y, 1);
}

void panel(const String &right, const char *footer) {
    const auto fg = bruceConfig.priColor, bg = bruceConfig.bgColor;
    tft.fillScreen(bg);
    tft.setTextDatum(0);
    tft.fillRect(0, 0, tftWidth, 27, fg);
    tft.setTextColor(bg, fg);
    textAt("NFC Inspector", 10, 6, 2);
    tft.setTextSize(1);
    tft.drawRightString(right, tftWidth - 10, 10, 1);
    tft.setTextColor(fg, bg);
    tft.drawFastHLine(10, tftHeight - 24, tftWidth - 20, fg);
    textAt(footer, 10, tftHeight - 16);
}

void field(int y, const String &label, const String &value) {
    textAt(label, 10, y + 4);
    textAt(value, 90, y, value.length() * 12 <= unsigned(tftWidth - 100) ? 2 : 1);
}

void details(const Tag &tag, int page) {
    const Model model = identify(tag);
    const int pages = tag.pageCount();
    panel(String(page + 1) + " / " + String(pages), page == 2 && tag.classicBlocks()
          ? "Turn: details   Press: Deep Scan   Back: exit"
          : "Turn: details    Press: rescan    Back: exit");
    if (page == 0) {
        textAt(model.name, 10, 35, tftWidth >= 300 ? 2 : 1);
        textAt(tag.classicBlocks() ? "SAK MATCH  /  COMPATIBLE PROFILE" :
               (model.userBytes ? "VERSION MATCH" : "FAMILY HINT"), 10, 56);
        field(74, "Vendor hint", manufacturer(tag));
        field(100, "UID", hexBytes(tag.uid, tag.uidSize, false));
        textAt("ISO 14443-A    13.56 MHz    " + String(tag.uidSize) + "-byte UID", 10, 128);
    } else if (page == 1) {
        uint8_t atqa[] = {uint8_t(tag.atqa >> 8), uint8_t(tag.atqa)};
        field(35, "ATQA", hexBytes(atqa, 2));
        field(63, "SAK", hexBytes(&tag.sak, 1));
        field(91, "ISO-DEP", tag.sak & 0x20 ? "Advertised" : "Not advertised");
        field(119, "NFC-DEP", tag.sak & 0x40 ? "Advertised" : "Not advertised");
    } else if (tag.classicBlocks()) {
        const unsigned blocks = tag.classicBlocks();
        field(34, "Total memory", String(blocks * 16) + " bytes");
        field(59, "Sectors", String(blocks == 256 ? 40 : blocks / 4));
        field(84, "Blocks", String(blocks) + " x 16 bytes");
        textAt("Nominal layout from SAK", 10, 112);
        textAt("Compatible chips may share this profile.", 10, 129);
    } else {
        field(34, "User memory", model.userBytes ? String(model.userBytes) + " bytes" : String("Unknown"));
        field(59, "NDEF area", tag.mapped() ? String(tag.areaBytes()) + " bytes" : String("Unknown"));
        String access = "Unknown";
        if (tag.mapped() && !(tag.cc[3] & 0x0f)) access = "Allowed";
        if (tag.mapped() && (tag.cc[3] & 0x0f) == 0x0f) access = "Denied";
        field(84, "CC write", access);
        textAt("CC       " + (tag.hasCC ? hexBytes(tag.cc, 4) : String("Unavailable")), 10, 112);
        textAt("Version  " + (tag.hasVersion ? hexBytes(tag.version, 8) : String("Unavailable")), 10, 129);
    }
}

} // namespace

namespace classic_inspector {
Result readSector(const Tag &expected, unsigned index, bool useB, UserKey &key, Sector &out) {
    if (index >= sectorCount(expected)) return Result::Error;
    I2CLease bus = i2cLeaseBus(I2CBusId::Sys);
    if (!bus) return Result::Error;
    bus.setClock(100000);
    bus.setTimeOut(50);
    InspectorReader reader(bus.wire());
    Tag current;
    switch (reader.inspect(current, true)) {
        case Scan::Empty: return Result::Missing;
        case Scan::Cancelled: return Result::Cancelled;
        case Scan::Error: return Result::Error;
        case Scan::Found: break;
    }
    if (!sameCard(expected, current)) return Result::WrongCard;
    if (reader.stop()) return Result::Cancelled;

    // Exactly one explicit key for the selected sector. No fallback or key list.
    const uint8_t block = trailer(index);
    const bool accepted = reader.nfc.mifareclassic_AuthenticateBlock(
        current.uid + current.uidSize - 4, 4, block, useB, key.data
    );
    const bool answered = nfc_inspector::validFrame(pn532_packetbuffer, 12, 0x41)
                          && pn532_packetbuffer[3] == 3;
    const bool denied = answered && pn532_packetbuffer[7] == 0x14;
    wipe(reader.nfc._key, sizeof(reader.nfc._key));
    wipe(pn532_packetbuffer, 14);
    wipe(key.data, sizeof(key.data));
    if (reader.stop()) return Result::Cancelled;
    if (!accepted || !answered) {
        out = Sector{denied ? State::NoAccess : State::Error};
        return Result::Done;
    }
    uint8_t request[] = {PN532_COMMAND_INDATAEXCHANGE, 1, MIFARE_CMD_READ, block};
    uint8_t reply[26] = {};
    const Scan result = reader.command(request, reply, sizeof(reply), 500);
    const bool valid = result == Scan::Found && nfc_inspector::validFrame(reply, sizeof(reply), 0x41)
                       && reply[3] == 19 && reply[7] == 0;
    // Discard the trailer immediately, including any readable Key B field.
    const Sector decoded = valid ? decode(reply + 8 + 6) : Sector{State::Error};
    wipe(reply, sizeof(reply));
    if (result == Scan::Cancelled) return Result::Cancelled;
    out = decoded;
    return Result::Done;
}
} // namespace classic_inspector

void nfcInspector() {
    if (bruceConfigPins.rfidModule != PN532_I2C_MODULE) {
        displayError("Select PN532-I2C in Config", true);
        return;
    }
    classic_inspector::Snapshot current, previous;
    while (!returnToMenu) {
        panel("NFC-A", "Back: cancel");
        textAt("Hold tag near antenna", 10, 57, tftWidth >= 270 ? 2 : 1);
        textAt("Reading public tag information", 10, 91);
        textAt("One tag at a time   /   15 seconds", 10, 109);
        Tag tag;
        Scan result = scanOnce(tag);
        if (result == Scan::Cancelled || returnToMenu) return;
        int page = 0;
        if (result == Scan::Found) {
            if (tag.classicBlocks()) {
                previous = current;
                current = classic_inspector::Snapshot{};
                current.count = classic_inspector::sectorCount(tag);
            }
            details(tag, page);
        }
        else {
            panel("NFC-A", "Press: retry    Back: exit");
            textAt(result == Scan::Empty ? "No NFC-A tag found" : "PN532 read error", 10, 60, tftWidth >= 265 ? 2 : 1);
            textAt("Move the tag closer and try again.", 10, 99);
        }
        while (!returnToMenu) {
            if (check(EscPress)) return;
            if (check(SelPress)) {
                if (page != 2 || !tag.classicBlocks()) break;
                classic_inspector::view(tag, current, previous);
                if (returnToMenu) return;
                details(tag, page);
                continue;
            }
            const int direction = int(check(NextPress)) - int(check(PrevPress));
            if (direction && result == Scan::Found) {
                const int count = tag.pageCount();
                page = (page + count + direction) % count;
                details(tag, page);
            }
            delay(15);
        }
    }
}
#endif
