#pragma once

#include <stdint.h>

namespace pn532_wait {
enum class Result { Ready, NoReader, Cancelled, Error };
using Progress = void (*)(unsigned secondsLeft);

// TgInitAsTarget has two distinct events. The controller acknowledges the
// command promptly, but the response is pending until a reader activates it.
// Never resend an acknowledged command just because the field is quiet.
template <class Device, class Wait>
Result start(Device &device, uint8_t *command, uint8_t length, Wait wait, Progress progress) {
    device.writecommand(command, length);
    delay(1);
    Result ack = wait(500, nullptr);
    if (ack == Result::Cancelled) return ack;
    if (ack != Result::Ready || !device.readack()) return Result::Error;
    delay(1);
    return wait(20000, progress);
}

template <class Ready, class Cancel>
Result poll(uint32_t limit, Progress progress, Ready ready, Cancel cancelled) {
    const uint32_t started = millis();
    unsigned previous = 0;
    for (;;) {
        if (cancelled()) return Result::Cancelled;
        if (ready()) return Result::Ready;
        const uint32_t elapsed = millis() - started;
        if (elapsed >= limit) return progress ? Result::NoReader : Result::Error;
        const unsigned remaining = (limit - elapsed + 999) / 1000;
        if (progress && previous != remaining) {
            progress(remaining);
            previous = remaining;
        }
        delay(2);
    }
}
} // namespace pn532_wait
