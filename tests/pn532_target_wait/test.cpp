// Host regression test. No radio, tag data or hardware required.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

static uint32_t clockMs;
static uint32_t millis() { return clockMs; }
static void delay(uint32_t ms) { clockMs += ms; }
#include "../../src/modules/rfid/pn532_target_wait.h"

using pn532_wait::Result;
static std::vector<unsigned> ticks;
static void tick(unsigned seconds) { ticks.push_back(seconds); }

struct Fake {
    unsigned sent = 0;
    unsigned reads = 0;
    bool ackValid = true;
    void writecommand(uint8_t *, uint8_t) { ++sent; }
    bool readack() { ++reads; return ackValid; }
};

static constexpr uint32_t never = UINT32_MAX;
struct Scenario {
    Fake device;
    uint32_t ackAt = 3, readerAt = never, backAt = never;
    uint32_t elapsed = 0;
    Result run(uint32_t start = 0) {
        ticks.clear();
        clockMs = start;
        auto wait = [&](uint32_t limit, pn532_wait::Progress progress) {
            auto ready = [&] { return millis() - start >= (device.reads ? readerAt : ackAt); };
            auto cancelled = [&] { return millis() - start >= backAt; };
            return pn532_wait::poll(limit, progress, ready, cancelled);
        };
        uint8_t dummy = 0;
        Result result = pn532_wait::start(device, &dummy, 1, wait, tick);
        elapsed = millis() - start;
        assert(device.sent == 1);
        return result;
    }
};

int main() {
    Scenario absent;
    assert(absent.run() == Result::NoReader && absent.elapsed == 20004);
    assert(absent.device.reads == 1 && ticks.size() == 20);
    for (unsigned i = 0; i < ticks.size(); ++i) assert(ticks[i] == 20 - i);

    Scenario slow;
    slow.readerAt = 8100;
    assert(slow.run() == Result::Ready && slow.elapsed == 8100);
    assert(ticks.size() == 9);
    Scenario immediate;
    immediate.readerAt = 4;
    assert(immediate.run() == Result::Ready && ticks.empty());

    Scenario fault;
    fault.ackAt = never;
    assert(fault.run() == Result::Error && fault.elapsed == 501);
    assert(fault.device.reads == 0 && ticks.empty());
    Scenario invalid;
    invalid.device.ackValid = false;
    assert(invalid.run() == Result::Error && invalid.elapsed == 3 && ticks.empty());

    Scenario earlyBack;
    earlyBack.backAt = 2;
    assert(earlyBack.run() == Result::Cancelled && earlyBack.elapsed == 3);
    assert(earlyBack.device.reads == 0);
    Scenario back;
    back.backAt = 3279;
    assert(back.run() == Result::Cancelled && back.elapsed == 3280);
    Scenario wrap;
    assert(wrap.run(UINT32_MAX - 1000) == Result::NoReader && wrap.elapsed == 20004);
    std::puts("PASS: missing reader, delayed and immediate reader, missing and invalid ACK, "
              "Back during ACK and activation, clock rollover. One command per attempt.");
}
