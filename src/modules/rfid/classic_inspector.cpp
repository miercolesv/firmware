#include "core/display.h"
#if defined(T_EMBED_1101)
#include "classic_inspector.h"
#include "core/mykeyboard.h"
#include "core/sd_functions.h"
#include <esp_random.h>

namespace classic_inspector {
namespace {
void label(int x, int y, const String &s, int size = 1) {
    tft.setTextSize(size);
    tft.drawString(s, x, y, 1);
}

void screen(const char *title, const char *counter, const char *footer) {
    auto fg = bruceConfig.priColor, bg = bruceConfig.bgColor;
    tft.fillScreen(bg);
    tft.setTextDatum(0);
    tft.fillRect(0, 0, tftWidth, 26, fg);
    tft.setTextColor(bg, fg);
    label(10, 5, title, 2);
    tft.setTextSize(1);
    tft.drawRightString(counter, tftWidth - 10, 9, 1);
    tft.setTextColor(fg, bg);
    tft.drawFastHLine(10, 146, tftWidth - 20, fg);
    label(10, 154, footer);
}

void drawMap(const Snapshot &map, unsigned selected) {
    char line[52];
    snprintf(line, sizeof(line), "%u / %u read", map.checked(), unsigned(map.count));
    screen("Deep Scan", line, "Turn: sector    Press: actions    Back: card");
    auto fg = bruceConfig.priColor, bg = bruceConfig.bgColor;
    for (unsigned i = 0; i < map.count; ++i) {
        const int x = 10 + 30 * (i % 10), y = 33 + 18 * (i / 10);
        const State state = map.sectors[i].state;
        char symbol = state == State::Read ? '+' : state == State::Unchecked ? '.' :
                      state == State::NoAccess ? 'x' : '!';
        uint16_t color = state == State::Read ? 0x4ea8 : state == State::Unchecked ? fg :
                         state == State::NoAccess ? 0xfa49 : 0xfe40;
        if (color == bg) color = fg;
        if (selected == i) tft.fillRect(x, y, 28, 16, fg);
        else tft.drawRect(x, y, 28, 16, color);
        tft.setTextColor(selected == i ? bg : color, selected == i ? fg : bg);
        snprintf(line, sizeof(line), "%02u%c", i, symbol);
        label(x + 5, y + 4, line);
    }
    tft.setTextColor(fg, bg);
    snprintf(line, sizeof(line), "Sector %02u   Blocks %u-%u   %s", selected, firstBlock(selected),
             trailer(selected), status(map.sectors[selected].state));
    label(10, 110, line);
    label(10, 130, ". unchecked   + read   x no access   ! error");
}

void waitBack() {
    while (!returnToMenu && !check(EscPress) && !check(SelPress)) delay(15);
}

void showRights(const Snapshot &map, unsigned index) {
    char title[24];
    snprintf(title, sizeof(title), "Sector %02u", index);
    const Sector &s = map.sectors[index];
    screen(title, "Permissions", "A/B = either key    - = never    Back: map");
    if (s.state != State::Read) {
        label(10, 48, status(s.state), 2);
        label(10, 84, "Select a known key to read permissions.");
    } else {
        label(10, 34, "Blocks");
        label(134, 34, "Read");
        label(226, 34, "Write");
        for (unsigned g = 0; g < 4; ++g) {
            char range[16];
            groupName(range, sizeof(range), index, g);
            const Rights r = permissions(s, g, index == 0 && g == 0);
            const int y = 49 + 20 * g;
            label(10, y, range, 2);
            label(134, y, rightName(r.read), 2);
            label(226, y, rightName(r.write), 2);
        }
        label(10, 132, "ACL = access bits only. Writes never tested.");
    }
    waitBack();
}

void compare(const Snapshot &map, const Snapshot &prior, unsigned index) {
    if (!prior.count) {
        displayError("Rescan another Classic", true);
        return;
    }
    unsigned same = 0, changed = 0;
    for (unsigned i = 0; i < map.count && i < prior.count; ++i) {
        if (map.sectors[i].state != State::Read || prior.sectors[i].state != State::Read) continue;
        if (!memcmp(map.sectors[i].code, prior.sectors[i].code, 4)) ++same;
        else ++changed;
    }
    screen("Compare", "Previous Classic", "Only sectors read on both cards are compared.");
    char line[52];
    snprintf(line, sizeof(line), "Prior %u sectors    Now %u sectors", unsigned(prior.count), unsigned(map.count));
    label(10, 36, line);
    snprintf(line, sizeof(line), "%u same   %u changed", same, changed);
    label(10, 57, line, 2);
    snprintf(line, sizeof(line), "Sector %02u   %s", index, difference(map, prior, index));
    label(10, 91, line, 2);
    label(10, 129, "Access conditions only.   Back: map");
    waitBack();
}

void save(const Snapshot &map, const Snapshot &prior) {
    if (!setupSdCard() || (!SD.exists("/BruceRFID") && !SD.mkdir("/BruceRFID")) ||
        (!SD.exists("/BruceRFID/Scans") && !SD.mkdir("/BruceRFID/Scans"))) {
        displayError("microSD unavailable", true);
        return;
    }
    char path[40];
    for (unsigned i = 0; i < 16; ++i) {
        snprintf(path, sizeof(path), "/BruceRFID/Scans/%08lX.csv", static_cast<unsigned long>(esp_random()));
        if (!SD.exists(path)) break;
        if (i == 15) { displayError("No free filename", true); return; }
    }
    File file = SD.open(path, FILE_WRITE);
    if (!file) { displayError("SD open failed", true); return; }
    size_t bytes = 0;
    bool ok = report(map, prior, [&](const char *line) {
        const size_t n = strlen(line);
        bytes += n;
        return file.write(reinterpret_cast<const uint8_t *>(line), n) == n;
    });
    file.flush();
    ok = ok && !file.getWriteError() && file.size() == bytes;
    file.close();
    if (!ok) {
        SD.remove(path);
        displayError("SD write failed", true);
    } else {
        screen("Report saved", "microSD", "Back: map");
        label(10, 59, path);
        label(10, 89, "No UID, keys or block contents");
        waitBack();
    }
}

void checkSector(const Tag &tag, Snapshot &map, unsigned index, bool useB) {
    UserKey key;
    String input = hex_keyboard("", 12, useB ? "Key B (12 hex)" : "Key A (12 hex)", true);
    const bool cancel = returnToMenu || !input.length() || input[0] == 27;
    const bool valid = !cancel && key.parse(input.c_str(), input.length());
    for (unsigned i = 0; i < input.length(); ++i) input[i] = 0;
    if (cancel) return;
    if (!valid) { displayError("Need 12 hex digits", true); return; }
    screen("Deep Scan", "One sector", "Back: cancel");
    label(10, 53, "Hold same card nearby", 2);
    label(10, 90, "Checking access conditions");
    Sector &s = map.sectors[index];
    const Result result = readSector(tag, index, useB, key, s);
    wipe(key.data, sizeof(key.data));
    if (returnToMenu || result == Result::Cancelled) return;
    if (result == Result::WrongCard) displayError("Different card", true);
    else if (result == Result::Missing) displayError("Card not found", true);
    else if (result == Result::Error) displayError("PN532 read error", true);
    else showRights(map, index);
}
} // namespace

void view(const Tag &tag, Snapshot &map, const Snapshot &prior) {
    if (!map.count || map.count != sectorCount(tag)) return;
    unsigned index = 0;
    drawMap(map, index);
    while (!returnToMenu) {
        if (check(EscPress)) return;
        if (check(SelPress)) {
            char title[32];
            snprintf(title, sizeof(title), "Deep Scan / Sector %02u", index);
            std::vector<Option> actions = {
                {"Read with Key A", [&]() { checkSector(tag, map, index, false); }},
                {"Read with Key B", [&]() { checkSector(tag, map, index, true); }},
                {"Permissions", [&]() { showRights(map, index); }},
                {"Compare previous", [&]() { compare(map, prior, index); }},
                {"Export CSV to SD", [&]() { save(map, prior); }},
                {"Back to map", []() {}}
            };
            loopOptions(actions, MENU_TYPE_SUBMENU, title);
            if (!returnToMenu) drawMap(map, index);
        } else {
            const int direction = int(check(NextPress)) - int(check(PrevPress));
            if (direction) {
                index = (index + map.count + direction) % map.count;
                drawMap(map, index);
            }
        }
        delay(15);
    }
}
} // namespace classic_inspector
#endif
