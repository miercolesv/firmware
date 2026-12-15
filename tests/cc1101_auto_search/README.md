# CC1101 Auto Search

Open **RF → Auto Search** on the LILYGO T-Embed CC1101 or CC1101 Plus. The scan starts immediately. Press Back to cancel or exit. On the results screen, press the encoder to scan again.

Each of five passes visits the 55 Bruce 1.17 presets within the [CC1101 operating bands](https://www.ti.com/product/CC1101). The scan omits 350.000 and 467.750 MHz. It runs independently of the configured fixed frequency and scan range and leaves them unchanged.

The score is the strongest of five visits, with each visit scored by the median of three RSSI readings. The top three presets appear in descending dBm order. Ties follow preset order. A peak below −85 dBm gets a possible-noise warning. This threshold is a display hint, not a calibrated noise measurement.

The receiver checks one preset at a time. Brief bursts and signals between presets can be missed. Nearby presets may respond to the same signal. A displayed frequency is a receiver setting, not a measured carrier frequency or a device identification. Auto Search reads signal strength only.

## Host test

From the repository root, run the following with Python 3 and a C++14 compiler.

```sh
python3 tests/cc1101_auto_search/run.py
```

This compiles the feature source against simulated buttons, display and CC1101 with the actual Bruce preset list. The test covers late peaks, isolated spikes, ties, rescans, cancellation, weak readings, screen bounds, radio errors and cleanup.

## Board build and checks

Use a recursive checkout and Bruce's standard PlatformIO setup.

```sh
pio run -e lilygo-t-embed-cc1101
```

On hardware, check the result against a known steady signal in a controlled setup. Cancel a pass, re-enter Auto Search, try a rescan, and check that RF Config still shows the original frequency. Confirm that the display and other RF views work normally after leaving.

### macOS build helper

Start with Git, Xcode Command Line Tools and Python 3.11 or 3.12. Run these commands in Terminal to build from a new checkout.

```sh
git clone --branch feature/cc1101-auto-search --depth 1 https://github.com/miercolesv/firmware.git bruce-auto-search
cd bruce-auto-search
bash tests/cc1101_auto_search/Build.command
```

The helper runs the host test, fetches submodules and uses a Python virtual environment inside `.pio`. It downloads the toolchain and dependencies on the first run. It verifies the merged image and prints its SHA-256 hash. It leaves the device untouched.

The output `Bruce-lilygo-t-embed-cc1101.bin` includes the bootloader, partition table and application. Use it only with an installation method that accepts a full image. Replacing a bootloader or partition table can remove a launcher or make existing data inaccessible. Back up your settings first.
