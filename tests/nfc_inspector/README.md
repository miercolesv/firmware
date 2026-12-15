# NFC Inspector for T-Embed CC1101 and Plus

Open **RFID → NFC Inspector** with **PN532-I2C** selected. Hold a single NFC-A tag near the antenna. Turn the encoder to change pages, press to rescan and press Back to cancel or exit. A scan waits up to 15 seconds for a tag.

## What the pages mean

- **Overview** shows a model matched by version or a family hint, plus a vendor hint, UID and UID length. A 4-byte ID cannot establish the chip vendor. A version match does not prove authenticity.
- **Protocol** shows ATQA, SAK and the advertised ISO-DEP and NFC-DEP capabilities. A shared response pattern can fit several products.
- **Memory** is available for Type 2 candidates. The nominal user memory comes from a known chip profile. The NDEF area comes from the tag's Capability Container (CC) and can be smaller. “CC write” reports the advertised policy only. The inspector never tests a write or checks individual lock bits. Unknown data stays unknown.

The inspector uses NFC-A selection, a public Type 2 manufacturer-page read and, for likely NXP Type 2 tags, a version query. It does not authenticate, read application content, write tags, emulate a card, or save scan history. Reading a tag can still advance a counter managed by the tag itself.

## References

The design takes inspiration from the Iceman Proxmark3 fork's [NFC-A information view](https://github.com/RfidResearchGroup/proxmark3/blob/c2bde38b30870ef98ef8bba6b6763f6b113b3d86/client/src/cmdhf14a.c) and [Type 2 version and CC reporting](https://github.com/RfidResearchGroup/proxmark3/blob/c2bde38b30870ef98ef8bba6b6763f6b113b3d86/client/src/cmdhfmfu.c). The PN532 implementation is independent and uses a small set of public identification facts.

NXP references include [AN10833](https://www.nxp.com/docs/en/application-note/AN10833.pdf), the [PN532 manual](https://www.nxp.com/docs/en/user-guide/141520.pdf), and the [NTAG210/212](https://www.nxp.com/docs/en/data-sheet/NTAG210_212.pdf), [NTAG213/215/216](https://www.nxp.com/docs/en/data-sheet/NTAG213_215_216.pdf), [NTAG213F/216F](https://www.nxp.com/docs/en/data-sheet/NTAG213F_216F.pdf) and [MIFARE Ultralight EV1](https://www.nxp.com/docs/en/data-sheet/MF0ULX1.pdf) data sheets.

## Verification

Run the host tests from the repository root with a C++14 compiler.

```sh
c++ -std=c++14 -Wall -Wextra -Werror tests/nfc_inspector/test.cpp -o /tmp/bruce-inspector-test
/tmp/bruce-inspector-test
```

On the device, try a personal NTAG sticker and check the family, UID and two sizes against its specification. For example, a standard NTAG215 can report 504 bytes of user memory and a 496-byte NDEF area. Try a second tag to check that old fields are cleared. Cancel an empty scan and then reopen the regular Read tag view to check that the PN532 was released.
