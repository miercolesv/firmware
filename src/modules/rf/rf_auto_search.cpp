#include "core/display.h"
#if defined(T_EMBED_1101)
#include "rf_auto_search.h"
#include "rf_utils.h"

namespace {
constexpr int presetCount = sizeof(subghz_frequency_list) / sizeof(subghz_frequency_list[0]);
constexpr int passes = 5;
constexpr int missing = -1000;

// Limit the sweep to TI's specified CC1101 bands, even if Bruce lists extras.
bool inBand(float f) {
    return (f >= 300 && f <= 348) || (f >= 387 && f <= 464) || (f >= 779 && f <= 928);
}

int medianOfThree(int a, int b, int c) {
    if (a > b) { int tmp = a; a = b; b = tmp; }
    if (c < a) return a;
    return c < b ? c : b;
}

struct Results {
    int peak[presetCount];
    int visits[presetCount] = {};
    Results() {
        for (auto &p : peak) p = missing;
    }
    void add(int i, int dbm) {
        if (dbm > peak[i]) peak[i] = dbm;
        ++visits[i];
    }
    void topThree(int (&best)[3]) const {
        best[0] = best[1] = best[2] = -1;
        for (int i = 0; i < presetCount; ++i) {
            if (!visits[i]) continue;
            for (int k = 0; k < 3; ++k) {
                if (best[k] >= 0 && peak[best[k]] >= peak[i]) continue;
                for (int j = 2; j > k; --j) best[j] = best[j - 1];
                best[k] = i;
                break;
            }
        }
    }
};

void line(const String &s, int y, int size) {
    tft.setTextSize(size);
    tft.drawString(s, 10, y, 1);
}

void screen(const Results &data, int round, int count) {
    int best[3];
    data.topThree(best);
    const int w = tftWidth, h = tftHeight;
    const bool done = round == passes;
    const int scale = w >= 270 ? 2 : 1;
    const uint16_t bg = bruceConfig.bgColor, fg = bruceConfig.priColor;
    tft.fillScreen(bg);
    tft.setTextDatum(0);
    tft.setTextColor(fg, bg);
    line(done ? String("AUTO SEARCH  /  RESULT") :
                String("AUTO SEARCH  /  ") + String(round + 1) + "/" + String(passes), 9, scale);
    tft.drawFastHLine(10, 32, w - 20, fg);
    if (best[0] < 0) {
        line(String(count) + " presets", 48, scale);
        line("Measuring RSSI...", 76, 1);
    } else {
        for (int k = 0; k < 3; ++k) {
            int i = best[k];
            if (i < 0) break;
            const int y = 41 + k * 28;
            String label = String(k + 1) + "  " + String(subghz_frequency_list[i], 3) +
                           " MHz  " + String(data.peak[i]) + " dBm";
            line(label, y, scale);
            int level = data.peak[i] + 110;
            if (level < 1) level = 1;
            if (level > 100) level = 100;
            tft.fillRect(10, y + 18, (w - 20) * level / 100, 3, fg);
        }
        line(data.peak[best[0]] < -85 ? "Weak peak / possible noise" : "Peak RSSI per preset",
             126, 1);
    }
    line(done ? "Press: rescan   Back: exit" : "Back: cancel", h - 17, 1);
}

bool sweep(Results &data, int count) {
    for (int pass = 0; pass < passes; ++pass) {
        screen(data, pass, count);
        for (int i = 0; i < presetCount; ++i) {
            if (check(EscPress)) return false;
            const float f = subghz_frequency_list[i];
            if (!inBand(f)) continue;
            // Keep Bruce's board-specific antenna switching and calibration.
            ELECHOUSE_cc1101.setSidle();
            setMHZ(f);
            ELECHOUSE_cc1101.SetRx();
            delay(5);
            const int a = ELECHOUSE_cc1101.getRssi();
            delay(1);
            const int b = ELECHOUSE_cc1101.getRssi();
            delay(1);
            const int c = ELECHOUSE_cc1101.getRssi();
            data.add(i, medianOfThree(a, b, c));
            // Same shared SPI workaround as Bruce's RF waterfall on T-Embed.
            tft.drawPixel(0, 0, bruceConfig.bgColor);
        }
    }
    return !check(EscPress);
}
} // namespace

void rf_auto_search() {
    if (bruceConfigPins.rfModule != CC1101_SPI_MODULE) {
        displayError("Select CC1101 in RF Config", true);
        return;
    }
    int count = 0;
    float first = 0;
    for (float f : subghz_frequency_list) {
        if (!inBand(f)) continue;
        if (!count) first = f;
        ++count;
    }
    if (!count) {
        displayError("No valid RF presets", true);
        return;
    }
    for (;;) {
        Results data;
        if (!initRfModule("rx", first)) {
            deinitRfModule();
            displayError("CC1101 not found", true);
            return;
        }
        ELECHOUSE_cc1101.setRxBW(200);
        bool complete = sweep(data, count);
        deinitRfModule();
        if (!complete) return;
        screen(data, passes, count);
        check(SelPress); // discard a click left over from entering the menu
        for (;;) {
            if (check(EscPress)) return;
            if (check(SelPress)) break;
            delay(15);
        }
    }
}
#endif
