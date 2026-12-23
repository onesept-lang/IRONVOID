# IRONVOID v0.1.1 — Windows audio bootstrap

This **first build** is a native Windows standalone audio test application using JUCE 8. It is not yet a NAM amp simulator. It validates that GitHub Actions can compile and package a GUI executable without installing Visual Studio on the player's PC.

## Download

Open the repository **Actions** tab, choose **Build IRONVOID Windows EXE**, then open the latest successful run. Download the `IRONVOID-v0.1.1-Windows-x64` artifact and extract `IRONVOID.exe`. The workflow runs automatically on pushes to `main`.

## Arturia MiniFuse 1 setup

1. Install the official MiniFuse driver and connect headphones or speakers at low volume.
2. Connect the guitar to input 1 in instrument/Hi-Z mode.
3. Open `Audio settings`; choose the interface input/output using ASIO (select the native Arturia MiniFuse driver), or WASAPI as fallback.
4. Disable hardware direct monitoring to hear only processed software audio.
5. Start with 48 kHz and 128 samples if supported. Output starts at -24 dB and audio is muted until `Enable audio`.
6. The test application provides **clean pass-through only**, with no amplifier or IR processing.

## Next milestones

- Connect native NeuralAmpModelerCore and NAM A2.
- Add IR convolution, gate, EQ, tuner and presets.
- Measure stability and real latency with MiniFuse 1, then validate ASIO on physical hardware.

No commercial models or IRs are bundled. JUCE is AGPLv3 or commercial, and redistribution must comply with its license. Build and device compatibility have not yet been validated.