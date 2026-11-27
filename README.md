# Crash Team Racing (CTR) - Wear OS & Android Port

A native C/C++ port of **Crash Team Racing** (PS1, 1999) based on the [CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK) decompilation, featuring a dedicated native engine and custom touch/gyroscope input stack built specifically for **Wear OS smartwatches** (Samsung Galaxy Watch 4/5/6/7/Ultra, Google Pixel Watch 1/2/3, Xiaomi Watch 2, etc.) and Android devices.

<p align="center">
  <img src="watch_ctr_gyro_demo.png" alt="Crash Team Racing on Wear OS - Gyroscope Steering and Smart Touch Overlay" width="800">
</p>

---

## ⌚ What We Ported & Built for Wear OS

We brought the complete 1999 PS1 classic to modern circular smartwatches running at full **60 FPS** using SDL3, native OpenGL ES 3.0, and 32-bit ARM execution:

- **🏎️ Gyroscope Steering (Tilt to Turn)**: Rotate your wrist naturally like a steering wheel to steer your kart left and right. It delivers ultra-responsive analog steering without blocking the small circular watch screen with on-screen joysticks.
- **🎮 Ergonomic Circular Touch Controls**: All essential PlayStation buttons are mapped directly along the watch's circular bezel with distinct color coding:
  - **`✕` (Bottom)**: Accelerate (Gas)
  - **`□` (Left)**: Brake & Reverse
  - **`○` (Right)**: Fire Weapon / Item
  - **`△` (Top)**: Switch Camera View
  - **`L1` / `R1` (Upper Shoulders)**: Hop & Power Slide (Drift Turbo Boost)
  - **`D-Pad` (`^`, `v`, `<`, `>`)**: Clean chevron arrows for menus and track select
  - **`START` (Center Banner)**: High-contrast center button to Pause / Resume
- **🛡️ Touch Guarding**: Touching buttons on the screen never interferes with or resets the gyroscope steering angle.
- **📳 Haptic Feedback**: Subtle vibration pulses on power slides, item activation, and pause.
- **📸 Built-in Print / Showcase Mode**: A developer toggle (`SHOW_CONTROLS_FOR_PRINT`) applies a high-contrast dark vignette and keeps all controls visible for clean promotional screenshots.

---

## 🚀 How to Build & Install for Wear OS

### 1. Build the Wear OS APK
```bash
cd android
./gradlew :wear:assembleDebug
```
Output APK:
`android/wear/build/outputs/apk/debug/wear-debug.apk`

### 2. Install on your Smartwatch via ADB Wi-Fi
```bash
adb connect <WATCH_IP>:<PORT>
adb install -r android/wear/build/outputs/apk/debug/wear-debug.apk
```

### 3. Game Disc Setup
CTR needs your own Crash Team Racing (USA) disc image. Open the app on the watch: it shows the transfer screen. Accepted: `.bin` + `.cue` (send both together), `.chd` (converted on the watch) or a raw-sector `.iso`/`.img`. Plain 2048-byte `.iso` files are refused (they lack the XA audio sectors). No internet needed:

| Route | How | Speed |
| :--- | :--- | :--- |
| **Wi-Fi** | Phone/PC on the same Wi-Fi as the watch (the router needs no internet): scan the QR or type the address, pick the files. | Fastest — use this for a full CD image |
| **Watch network** | No router: long-press the QR (or tap when there is no Wi-Fi). Scan QR 1 to join the watch's own network, tap, scan QR 2. Not every watch supports it. | Fast |
| **Bluetooth** | Companion phone app (`android/companion`, same package and signing key as the watch app). Switches to Wi-Fi by itself when it can reach the watch. | Slow for a CD image (can take an hour); fine as a last resort |

The disc is checked (raw MODE2 sectors, boot file `SCUS_944.26`) and saved as `ctr-u.bin`. You can also `adb push` it to `/sdcard/Android/data/com.ctrnative.wear/files/assets/ctr-u.bin`. **No build ever contains game data.**

---

## 📱 Building for Android Phones / Tablets

```bash
cd android
./gradlew :app:assembleDebug
```
Output APK: `android/app/build/outputs/apk/debug/app-debug.apk`

---

## 📜 Credits & Acknowledgments

- Original game by **Naughty Dog** and **Sony Computer Entertainment** (1999).
- Reverse engineering and decompilation by the [CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK) project.
- Powered by [SDL3](https://github.com/libsdl-org/SDL).
