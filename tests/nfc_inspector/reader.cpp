// Simulate the PN532's I2C status, ACK, and response phases independently.
// No interrupt is available. The card can arrive well after polling starts.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#define T_EMBED_1101 1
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
bool check(Key key) {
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
    void drawFastHLine(int, int, int, int) {}
} tft;
void displayError(const char *, bool) { assert(false); }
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
            else data = {0xd5,0x4b,1,1,0,2,0x18,4,1,2,3,4};
        } else if (request == Bytes{0x40,1,0x30,0})
            data = {0xd5,0x41,0,4,1,2,0x8f,3,4,5,6,0x04,0,0,0,0xe1,0x10,0x3e,0};
        else if (request == Bytes{0x40,1,0x60}) data = {0xd5,0x41,0,0,4,4,2,1,0,0x11,3};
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

void run(Scenario which) {
    scenario = which;
    rows.clear();
    pages = polls = resets = begins = exchanges = clockMs = 0;
    nfcInspector();
    assert(resets == 1 && openReaders == 0 && request.empty());
    if (which != Scenario::Sticker) assert(exchanges == 0);
}
bool shows(const char *s) { return std::find(rows.begin(),rows.end(),s) != rows.end(); }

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
    puts("PASS: delayed 4K, missing response, retry, no card, Back, ACK failure, NTAG215 and cleanup.");
}
