// Simulate the PN532's I2C status, ACK, and response phases independently.
// No interrupt is available. The card can arrive well after polling starts.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <cstring>
#include <string>
#include <vector>

#define T_EMBED_1101 1
#define MIFARE_CMD_READ 0x30
#define MENU_TYPE_SUBMENU 1
#define FILE_WRITE "w"
uint8_t pn532_packetbuffer[240];
unsigned auths;
bool deny, badFrame, extendedUid;
#define PN532_IRQ 17
#define PN532_RF_REST 45
#define PN532_I2C_MODULE 1
#define PN532_COMMAND_RFCONFIGURATION 0x32
#define PN532_COMMAND_INLISTPASSIVETARGET 0x4a
#define PN532_COMMAND_INDATAEXCHANGE 0x40
#define PN532_MIFARE_ISO14443A 0
#define PN532_I2C_READY 1

using Bytes = std::vector<uint8_t>;
enum Key { EscPress, SelPress, NextPress, PrevPress };
enum class Scenario { Classic, Sticker, NoCard, NoReply, OneLostReply, Cancel, BadAck };
Scenario scenario;
uint32_t clockMs, readyAt;
unsigned pages, polls, resets, begins, exchanges, openReaders;
bool returnToMenu = false, acknowledged;
Bytes request;
std::vector<std::string> rows;

uint32_t millis() { return clockMs; }
void delay(unsigned v) { clockMs += v; }
std::vector<Key> script;
bool interactive;
bool check(Key key) {
    if (interactive) {
        if (script.empty() || script.front() != key) return false;
        script.erase(script.begin());
        return true;
    }
    if (key == EscPress)
        return (scenario == Scenario::Cancel && clockMs >= 300) || pages >= 4 ||
               (pages == 2 && (scenario == Scenario::NoCard || scenario == Scenario::NoReply ||
                               scenario == Scenario::BadAck));
    return key == NextPress && pages >= 2;
}

struct String : public std::string {
    using std::string::string;
    String(int v) : std::string(std::to_string(v)) {}
    String(std::string v) : std::string(v) {}
};
int tftWidth = 320, tftHeight = 170;
struct { uint16_t bgColor = 0, priColor = 1; } bruceConfig;
struct { int rfidModule = PN532_I2C_MODULE; } bruceConfigPins;
struct {
    int size = 1;
    void setTextSize(int s) { size = s; }
    void setTextDatum(int) {}
    void drawString(const String &s, int x, int y, int) {
        assert(x >= 0 && x + 6 * size * int(s.length()) <= tftWidth && y + 8 * size <= tftHeight);
        rows.push_back(s);
    }
    void drawRightString(const String &, int, int, int) {}
    void fillScreen(int) { ++pages; }
    void setTextColor(int, int) {}
    void fillRect(int, int, int, int, int) {}
    void drawRect(int x, int y, int w, int h, int) {
        assert(x >= 0 && x+w <= 320 && y >= 0 && y+h <= 170);
    }
    void drawFastHLine(int, int, int, int) {}
} tft;
void displayError(const char *msg, bool) { rows.push_back(msg); }
struct Option { String label; std::function<void()> operation; };
unsigned action;
void loopOptions(std::vector<Option> &items, int, const char *) { items.at(action).operation(); }
String input;
String hex_keyboard(const String &, int n, const String &, bool masked) {
    assert(n == 12 && masked);
    return input;
}
std::string reportText;
bool mounted, failWrite, removed;
uint32_t esp_random() { return 123; }
bool setupSdCard() { return mounted; }
struct File {
    operator bool() const { return true; }
    size_t write(const uint8_t *s, size_t n) {
        if (failWrite) return 0;
        reportText.append(reinterpret_cast<const char *>(s), n);
        return n;
    }
    void flush() {}
    int getWriteError() { return 0; }
    size_t size() { return reportText.size(); }
    void close() {}
};
struct {
    bool exists(const char *) { return false; }
    bool mkdir(const char *) { return true; }
    void remove(const char *) { removed = true; }
    File open(const char *path, const char *) {
        assert(!strcmp(path,"/BruceRFID/Scans/0000007B.csv"));
        reportText.clear();
        return {};
    }
} SD;
enum class I2CBusId { Sys };
struct TwoWire {};
struct I2CLease {
    operator bool() const { return true; }
    void setClock(int) {}
    void setTimeOut(int) {}
    TwoWire *wire() { return nullptr; }
};
I2CLease i2cLeaseBus(I2CBusId) { return {}; }

struct Adapter {
    Adapter() { ++openReaders; }
    ~Adapter() { --openReaders; }
    void setExternalWire(bool) {}
    bool read(uint8_t *buf, size_t len) {
        if (len == 1) {
            const bool lost = scenario == Scenario::NoReply ||
                              (scenario == Scenario::OneLostReply && polls == 1);
            buf[0] = clockMs >= readyAt && !(lost && acknowledged && request[0] == 0x4a);
            return true;
        }
        assert(acknowledged && clockMs >= readyAt);
        Bytes data;
        if (request == Bytes{0x32,5,0xff,1,2}) data = {0xd5,0x33};
        else if (request == Bytes{0x4a,1,0}) {
            if (scenario == Scenario::NoCard || clockMs < 350) data = {0xd5,0x4b,0};
            else if (scenario == Scenario::Sticker) data = {0xd5,0x4b,1,1,0,0x44,0,7,4,1,2,3,4,5,6};
            else if (extendedUid) data = {0xd5,0x4b,1,1,0,0x42,0x18,7,4,9,7,1,2,3,4};
            else data = {0xd5,0x4b,1,1,0,2,0x18,4,1,2,3,4};
        } else if (request == Bytes{0x40,1,0x30,0})
            data = {0xd5,0x41,0,4,1,2,0x8f,3,4,5,6,0x04,0,0,0,0xe1,0x10,0x3e,0};
        else if (request == Bytes{0x40,1,0x60}) data = {0xd5,0x41,0,0,4,4,2,1,0,0x11,3};
        else if (request == Bytes{0x40,1,0x30,255})
            data = {0xd5,0x41,0,9,9,9,9,9,9,0xff,0x07,0x80,0,8,8,8,8,8,8};
        else assert(false);
        Bytes frame{1,0,0,255,uint8_t(data.size()),uint8_t(-data.size())};
        uint8_t sum = 0;
        for (auto v : data) { sum -= v; frame.push_back(v); }
        frame.push_back(sum);
        frame.push_back(0);
        assert(frame.size() <= len);
        std::copy(frame.begin(),frame.end(),buf);
        request.clear();
        return true;
    }
};
struct Adafruit_PN532 {
    Adapter *i2c_dev = new Adapter;
    Adafruit_PN532(int,int,TwoWire *) {}
    void reset() { ++resets; request.clear(); }
    bool begin() { ++begins; request.clear(); return true; }
    int getFirmwareVersion() { return 1; }
    int8_t _key[6];
    bool mifareclassic_AuthenticateBlock(uint8_t *uid, unsigned len, unsigned block,
                                          bool useB, uint8_t *data) {
        ++auths;
        assert(block == 255 && len == 4 && uid[0] == 1 && useB != extendedUid);
        assert(data[0] == 0x12 && data[5] == 0xbc);
        memcpy(_key, data, 6);
        Bytes response{0,0,0xff,3,0xfd,0xd5,0x41,uint8_t(deny ? 0x14 : 0),uint8_t(deny ? 0xd6 : 0xea),0};
        if (badFrame) response[8] ^= 1;
        std::copy(response.begin(),response.end(),pn532_packetbuffer);
        return !deny;
    }
    void writecommand(uint8_t *p, size_t n) {
        assert(request.empty());
        request.assign(p,p+n);
        if (p[0] == 0x4a) ++polls;
        if (p[0] == 0x40) ++exchanges;
        acknowledged = false;
        readyAt = clockMs + 2;
    }
    bool readack() {
        assert(!acknowledged && clockMs >= readyAt);
        acknowledged = true;
        readyAt = clockMs + 18;
        return scenario != Scenario::BadAck;
    }
};

#include "nfc_inspector.cpp"
#include "classic_inspector.cpp"

void run(Scenario which) {
    scenario = which;
    rows.clear();
    pages = polls = resets = begins = exchanges = clockMs = 0;
    nfcInspector();
    assert(resets == 1 && openReaders == 0 && request.empty());
    if (which != Scenario::Sticker) assert(exchanges == 0);
}
bool shows(const char *s) { return std::find(rows.begin(),rows.end(),s) != rows.end(); }

void deepTests() {
    using namespace classic_inspector;
    scenario = Scenario::Classic;
    rows.clear();
    pages = exchanges = clockMs = 0;
    interactive = true;
    Tag t;
    t.uidSize = 4;
    t.atqa = 2;
    t.sak = 0x18;
    for (unsigned i = 0; i < 4; ++i) t.uid[i] = i+1;
    Snapshot map, prior;
    map.count = 40;
    action = 1;
    input = "123456789abC";
    script = {PrevPress, SelPress};
    // Acknowledge the result then leave the map via Back.
    // These are consumed only after the PN532 transaction.
    script.push_back(SelPress);
    script.push_back(EscPress);
    view(t, map, prior);
    assert(script.empty() && auths == 1 && exchanges == 1 && map.checked() == 1);
    assert(shows("Deep Scan") && shows("ACL 255") && shows("250-254") && shows("39+"));
    for (auto v : pn532_packetbuffer) assert(v == 0);
    prior = map;
    script = {EscPress};
    compare(map, prior, 39);
    assert(shows("1 same   0 changed"));
    save(map, prior);
    assert(shows("microSD unavailable"));
    mounted = true;
    script = {EscPress};
    save(map, prior);
    assert(shows("Report saved") && reportText.find("39,Read,ACL 255,A,A,Same") != std::string::npos);
    for (const char *secret : {"01020304","123456789abC","090909090909","080808080808"})
        assert(reportText.find(secret) == std::string::npos);
    failWrite = true;
    save(map, prior);
    assert(removed && shows("SD write failed"));
    input = "bad";
    checkSector(t, map, 39, true);
    assert(auths == 1 && shows("Need 12 hex digits"));
    input = "123456789abC";
    t.uid[1] = 77;
    checkSector(t, map, 39, true);
    assert(auths == 1 && shows("Different card") && map.checked() == 1);
    t.uid[1] = 2;
    script = {EscPress};
    checkSector(t, map, 39, true);
    assert(auths == 1 && map.checked() == 1);
    deny = true;
    script = {SelPress};
    checkSector(t, map, 39, true);
    assert(map.sectors[39].state == State::NoAccess && auths == 2 && exchanges == 1);
    badFrame = true;
    script = {SelPress};
    checkSector(t, map, 39, true);
    assert(map.sectors[39].state == State::Error && auths == 3 && exchanges == 1);
    deny = badFrame = false;
    extendedUid = true;
    action = 0;
    rows.clear();
    script = {NextPress, NextPress, SelPress, PrevPress, SelPress, SelPress, EscPress, EscPress};
    nfcInspector();
    assert(auths == 4 && exchanges == 2 && shows("39+") && shows("ACL 255"));
    assert(!openReaders && script.empty());
    puts("PASS: map, one selected sector, no retries, card swap, cancel, CSV, SD failures and cleanup.");
}

int main() {
    run(Scenario::Classic);
    assert(polls > 1 && begins == 1 && pages == 4 && shows("MIFARE Classic 4K"));
    assert(shows("4096 bytes") && shows("40") && shows("256 x 16 bytes") && shows("01020304"));
    run(Scenario::OneLostReply);
    assert(begins == 2 && polls == 2 && shows("MIFARE Classic 4K"));
    run(Scenario::NoReply);
    assert(begins == 2 && shows("PN532 read error") && clockMs < 3000);
    run(Scenario::NoCard);
    assert(polls > 1 && shows("No NFC-A tag found") && clockMs >= 14850 && clockMs < 15100);
    run(Scenario::Cancel);
    assert(pages == 1 && clockMs < 350);
    run(Scenario::BadAck);
    assert(begins == 2 && shows("PN532 read error"));
    run(Scenario::Sticker);
    assert(exchanges == 2 && shows("NTAG215") && shows("504 bytes") && shows("496 bytes"));
    deepTests();
    puts("PASS: delayed 4K, missing response, retry, no card, Back, ACK failure, NTAG215 and cleanup.");
}
