# CTR Native - Android & Wear OS Ports

This project brings Crash Team Racing to Android devices via SDL3, supporting both standard Android phones/tablets (`:app`) and **Wear OS smartwatches** (`:wear`).

---

## ⌚ Wear OS Smartwatch Port (`:wear`)

Features **Gyroscope Steering** (rotate your wrist left/right like a steering wheel to drive) and a **Circular Touch Overlay** mapped along the watch bezel.

### Building Wear OS APK
```bash
./gradlew :wear:assembleDebug
```
Output: `android/wear/build/outputs/apk/debug/wear-debug.apk`

### Installing on Watch via Wi-Fi ADB
```bash
adb connect <WATCH_IP>:<PORT>
adb install -r wear/build/outputs/apk/debug/wear-debug.apk
```

---

## 📱 Android Phone Port (`:app`)

### Building Phone APK
```bash
./gradlew :app:assembleDebug
```
Output: `android/app/build/outputs/apk/debug/app-debug.apk`

---

## 📦 Assets Setup

No game data is included. On first launch the app asks for your own Crash Team Racing NTSC-U
disc image through the system file picker:
1. Pick a raw `.bin` (MODE2/2352), a `.chd` (converted on the phone), or a `.cue` together with its
   `.bin` (select both). A raw-sector `.iso`/`.img` works too; a 2048-byte `.iso` is refused.
2. The disc is checked (boot file `SCUS_944.26`) and kept only as
   `/storage/emulated/0/Android/data/com.ctrnative/files/assets/ctr-u.bin` (the game streams from it).
   Temporary copies are deleted; your original file is not changed. No storage permission is needed.
3. Or prepare it on a computer and copy it with `./build-with-rom.sh --install SERIAL` (see the main README).
   A plain `adb push` to that path before the first launch creates folders the app may not read on Android 11+.

Updating from 0.1.0-beta.7.3 or older removes, once, the copies the old in-game picker left in the
app's internal storage (a valid `ctr-u.bin` there is moved to the path above first).

## 🛠️ Troubleshooting

- **Logs**: Run `adb logcat -s CTR-Native:V CTRNativeInput:V SDL:V AndroidRuntime:E`
- **OpenGL**: Requires an **OpenGL ES 3.0** compatible GPU driver.
