# PN532 reader-wait regression

Run from the root of the firmware checkout on a computer with a C++14 compiler.

```sh
c++ -std=c++14 -Wall -Wextra -Werror tests/pn532_target_wait/test.cpp -o /tmp/bruce-wait-test
/tmp/bruce-wait-test
```

The test simulates the clock and two independent PN532 notifications. It verifies cancellation, timeout classification and the countdown without exercising the RF hardware.

## T-Embed CC1101 and Plus checks

1. Open RFID → Emulate NDEF and choose a short text record. With no reader present, check that the countdown runs once and ends with “No NFC reader detected.” The mode should close without an automatic retry.
2. Repeat and press Back during the countdown. Check that the menu returns without an error dialog. Reopen Read tag and confirm a personal NFC sticker still reads.
3. Using a personal NFC sticker containing a short public text record, choose Emulate tag. Wait at least six seconds and hold an NFC phone in reader mode nearby. Verify the countdown stops on activation and Back still works.
4. Exit and re-enter the mode. Confirm the countdown starts over. Check that RF → Auto Search still appears.

This change covers wait handling on the built-in PN532. It does not change the types of tags or the content the chip supports.
