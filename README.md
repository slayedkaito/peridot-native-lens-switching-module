# POCO F6 (`peridot`) Native SAT Logical Lens Switching Module

Universal **Magisk / KernelSU / KernelSU-Next / APatch** module that unlocks native multi-camera **SAT (Smooth Auto-Transition) logical lens switching (`0.6× ↔ 1× ↔ 2×+`)**, **Live Photo (Motion Photo)**, and **customizable Smooth Cinema Zoom** on the **Xiaomi POCO F6 / Redmi Turbo 3 (`peridot`)** across Stock HyperOS, Leica Camera mods, Port ROMs, and AOSP MiCam.

Instead of shipping pre-patched proprietary ROM binaries that break on every OS update, this module ships a tiny native ARM64 C binary (**`peridot_patcher`**) that dynamically patches your device's **own** `/odm` HAL libraries and installed `com.android.camera` APK on the fly.

---

## Editions (Available in [Releases](https://github.com/slayedkaito/peridot-native-lens-switching-module/releases))

| Feature | Standard Universal Edition (`v3.5`) | Smooth Cinema Edition (`v3.7`) |
| :--- | :---: | :---: |
| Native Logical Multi-Cam SAT (`0.6× ↔ 1× ↔ 2×+`) | Yes | Yes |
| `1×` Cold-Start Glitch & `>10×` Zoom Fix (`mfl` code-cave) | Yes | Yes |
| Automatic Live Photo / Motion Photo Unlock | Yes | Yes |
| Universal `com.android.camera` Auto-Patching (HyperOS / Leica / Port / AOSP) | Yes | Yes |
| Native HyperOS **Smooth Zoom** Toggle in `Camera Settings → General` | — | **Yes** (`Smooth animation` / `Default animation`) |
| Native HyperOS **Zoom Animation Speed** Pill Slider (`160–1000 ms`, magnetic presets) | — | **Yes** |

---

## Why POCO F6 Cannot Do SAT Out-of-the-Box (And How This Module Forces It)

Hardware-wise, the **Snapdragon 8s Gen 3 (`SM8635`) ISP** and Qualcomm's **CamX / CHI Multi-Camera Framework (`MCX`)** on the POCO F6 (`peridot`) are **100% capable of real-time dual-sensor logical SAT** (`0.6×` Ultrawide IMX355 ↔ `1×` Main IMX882 ↔ `2×+`).

However, Xiaomi intentionally locked out native SAT on POCO F6 (product segmentation vs flagship Xiaomi series) across **6 separate software/HAL layers**. If even **one** of these 6 locks remains intact, SAT either fails to initialize, crashes the camera HAL, or stays hidden in the UI. This module systematically unlocks all 6:

| Layer | Stock POCO F6 Limitation (Why SAT Fails) | How This Module Unlocks It |
| :--- | :--- | :--- |
| **1. Logical Camera Table**<br>(`libchxlogicalcameratable.so`) | Logical back camera `roleId 60` (`0x3c`) only allocates a **4-byte (`1 × int32`)** physical sensor list containing `{63}` (Main IMX882 only). Ultrawide (`roleId 62` / `0x3e`) is deliberately excluded, so Camera2 cannot switch lenses inside one logical session. | **`patch-logtable`** patches the ARM64 allocation instruction from `mov w0, #0x4` → `mov w0, #0x8` (8 bytes = 2 sensors) and rewrites the table body to populate **`{63, 62}`** (Main + Ultrawide) under `roleId 60`. |
| **2. Missing CHI Transition Node**<br>(`/odm/lib64/camera/components/`) | `com.xiaomi.node.smooth_transition.so` is omitted from POCO F6's `/odm` partition. When the CHI topology tries to build a SAT multi-cam pipeline, node loading fails and the session aborts. | **`customize.sh`** clones the ROM's own ABI-matched Qualcomm **`com.qti.node.dummysat.so`** as `com.xiaomi.node.smooth_transition.so`, allowing the CHI SAT graph to instantiate cleanly. |
| **3. CamX & Overlap Configs**<br>(`camxoverridesettings.txt`,<br>`proj_overlap_config.json`) | Stock overrides leave MFL/SAT zoom buttons disabled and floor `minDigitalZoomVideo` at `1.0` (blocking `0.6×` in video). `proj_overlap_config.json` also lacks the `2560x1920` overlap stream entry needed for dual-sensor handoff. | **`patch-camx`** enables `enableMFL=TRUE`, `enableSatZoomingButton=TRUE`, `minDigitalZoomVideo=0.6`, prepends `0.6:` to `satZoomButton`, and **`patch-overlap`** inserts `2560x1920` into `proj_overlap_config.json`. |
| **4. AnchorSync Buffer Check**<br>(`libchifeature2.so`,<br>`com.qti.chi.override.so`) | Because Main (IMX882) and Ultrawide (IMX355) have different native sensor resolutions, `ChiFeature2Base::PopulateVirtualBufferNegotiationOptions` computes `mul w25, w20, w21; mul w24, w19, w26; cmp w25, w24; b.hi <bad_dims>` and rejects the SAT stream with `"Bad dimensions"`. | **`patch-anchorsync`** locates that exact ARM64 sequence (with a register-agnostic fallback for different compiler builds) and replaces `b.hi <bad_dims>` with **`NOP` (`0xD503201F`)**, letting buffer negotiation succeed across mismatched sensors. |
| **5. MFL Cold-Start & >10× State Bug**<br>(`com.qualcomm.mcx.policy.mfl.so`) | With dual-sensor logical SAT forced on, Qualcomm's `OnGetRecommendedStateDefault()` leaves `cam2` unprimed on initial frames `0..3` (causing a solid-color/green glitch on `1×` cold start) and mishandles active-sensor state above `10×` zoom. | **`patch-mfl-prime`** parses the ELF64 executable `PT_LOAD` segment, hooks `str wV, [xB, #0x168]`, and branches to an injected ARM64 **code cave** that inspects `pFrameNumber` on the stack to prime `cam2` during frames `0..3` and stabilize `>10×` zoom. |
| **6. Xiaomi Camera App Gate**<br>(`com.android.camera` DEX + `system.prop`) | Even after the HAL fully supports SAT, Xiaomi's Camera APK hardcodes `DataItemFeature.isSupportedOpticalZoom() == false` for `peridot`, keeping Photo SAT disabled in the app. | **`system.prop`** sets `camera.sat.enabled=1`, and **`patch-camera-apk`** surgically patches `isSupportedOpticalZoom()Z` inside the installed APK's `classes*.dex` (including R8-obfuscated HyperOS 3/4 Camera 6.6 builds) to return `true`. |

---

## How the Module Works

```
[Flash ZIP in KernelSU / Magisk / APatch]
                  │
                  ▼
          ┌───────────────┐
          │ customize.sh  │  (Install-time patching)
          └───────┬───────┘
                  ├── Patches ROM's own /odm HAL configs & .so binaries
                  │   into $MODPATH/system/odm/...
                  ├── Clones ROM's dummysat.so → com.xiaomi.node.smooth_transition.so
                  └── Unmounts any old bind-mount & patches installed MiuiCamera APK
                      into $MODPATH/apk/camera_photo_sat.apk
                  │
                  ▼  (After Reboot)
          ┌───────────────┐
          │  system.prop  │  Sets camera.sat.enabled=1
          │               │  & ro.product.camera.livephoto.support=1
          └───────┬───────┘
                  ▼
          ┌───────────────┐
          │  service.sh   │  (Post-boot daemon)
          └───────┬───────┘
                  ├── 1. Fallback /odm overlay & bind-mount (if metamodule/mountify
                  │      did not mount /odm) + restarts camera HAL provider
                  ├── 2. Detects current com.android.camera APK path (/product, /system,
                  │      or /data/app) and compares size:mtime stamp (.src_stamp)
                  ├── 3. Re-patches APK automatically if MiuiCamera was updated
                  └── 4. Safely bind-mounts patched APK + empty oat/arm64 dir,
                         clears dalvik-cache, sets SELinux contexts, and force-stops camera
```

### Key Runtime Mechanisms
1. **Zero-ROM-Dependency Overlaying (`/odm`)**:
   - All HAL files are generated from the phone's own `/odm` partition during `customize.sh`, so vendor library versions and ABI symbols always match your exact ROM build.
   - `service.sh` verifies every `/odm` file after boot (`cmp -s`) and falls back to `mount -t overlay` / `mount -o bind` with proper `u:object_r:vendor_file:s0` SELinux contexts if the root manager didn't overlay `/odm`, then restarts `vendor.qti.camera.provider-service_64` and `cameraserver`.
2. **Universal `com.android.camera` Bind-Mount & ART Cache Invalidation**:
   - Works regardless of whether Xiaomi Camera lives in `/product/priv-app`, `/system_ext`, or `/data/app` (e.g., Leica Camera updates).
   - Stores a `size:mtime` stamp (`apk/.src_stamp`) so if you update the Camera app later, `service.sh` automatically re-patches the new APK on the next boot.
   - Bind-mounts an empty directory over `oat/arm64` and clears `/data/dalvik-cache/arm64/*MiuiCamera*` so ART executes the patched DEX bytecode instead of stale pre-compiled `.odex`/`.vdex` code.

---

## How `peridot_patcher` Works

`peridot_patcher` (`src/peridot_patcher.c`) is a standalone, zero-dependency C binary compiled for `aarch64-linux-android` that performs both **Qualcomm CamX/CHI HAL binary patching** and **in-place Android DEX bytecode patching**.

### 1. Camera HAL Patches

| Command | Target File | What It Does |
| :--- | :--- | :--- |
| `patch-camx` / `patch-camx-smooth` | `/odm/etc/camera/camxoverridesettings.txt` | Enables MFL (`enableMFL=TRUE`), enables SAT zoom buttons (`enableSatZoomingButton=TRUE`), lowers video min digital zoom to `0.6` (`minDigitalZoomVideo=0.6`), and injects `0.6:` into `satZoomButton` zoom stops. |
| `patch-overlap` | `/odm/etc/camera/mihal_overlap/proj_overlap_config.json` | Inserts the `2560x1920` resolution entry into the overlap config so logical SAT streams negotiate cleanly without buffer size mismatches. |
| `patch-anchorsync` | `/odm/lib64/libchifeature2.so`<br>`/odm/lib64/hw/com.qti.chi.override.so` | Locates the `AnchorSync` dimension validation branch in ARM64 machine code and surgically NOPs (`0xD503201F`) the rejection check that otherwise blocks SAT transitions with `"Bad dimensions"`. |
| `patch-logtable` | `/odm/lib64/camera/libchxlogicalcameratable.so` | Patches the logical camera role table for `roleId 60` (back logical SAT camera) to map to physical camera roles `{63, 62}` (Main + Ultrawide) natively. |
| *(Copy in `customize.sh`)* | `/odm/lib64/camera/components/com.xiaomi.node.smooth_transition.so` | Copies the ROM's own `com.qti.node.dummysat.so` as `com.xiaomi.node.smooth_transition.so` so the CamX CHI topology can instantiate the SAT transition node cleanly. |
| `patch-mfl-prime` | `/odm/lib64/com.qualcomm.mcx.policy.mfl.so` | Injects an ARM64 **code-cave** patch into the Qualcomm MFL (Multi-Camera Framework Logic) policy binary that primes secondary camera `cam2` on frames `0..3` (fixing the `1×` cold-start solid-color glitch) and fixes active-sensor selection at `>10×` zoom. |

### 2. Universal Xiaomi Camera APK / DEX Patcher (`patch-camera-apk` & `patch-camera-apk-smooth`)

`peridot_patcher` parses the APK's ZIP structure and every `classes*.dex` directly in memory—updating DEX Adler-32 checksums and SHA-1 signatures automatically—without requiring `apktool`, `smali`, or re-signing the system APK:

1. **Photo SAT Unlock (`isSupportedOpticalZoom`)**:
   - Scans DEX string/method tables to locate `DataItemFeature.isSupportedOpticalZoom()Z` (works even when R8-obfuscated, e.g., `LJe/b;->K1()Z` on HyperOS 3/4 Camera 6.6).
   - Performs a surgical 1-byte bytecode edit (`const/4 v0, 0x0` → `const/4 v0, 0x1`) or universal `return-true` patch so Photo mode enables full optical/logical SAT zoom.
2. **Live Photo / Motion Photo Unlock (`dex_patch_livephoto`)**:
   - Finds both Java (`()Z`) and Kotlin (`()Ljava/lang/Object;`) Live Photo support getters and patches them to return `true` / `Boolean.TRUE`.
3. **Smooth Cinema Zoom Bytecode Hooks (`dex_patch_smooth_zoom`)** *(Smooth Edition)*:
   - **Rule A2**: Patches R8-outlined `LinearInterpolator` helper methods on `ValueAnimator` to `FastOutSlowInInterpolator` (or `AccelerateDecelerateInterpolator`).
   - **Rule A (In-Place 26-Byte Dynamic Hook)**: Locates the lens-transition `ValueAnimator` duration calculation (`sub-float ... int-to-long + setDuration`) and replaces the 26-byte sequence **in-place** (zero DEX table shifts!) with:
     ```java
     Class.forName("onResume").newInstance().equals(va);
     ```
     Using existing strings/methods already present in the APK's DEX tables (`"onResume"`, `Class.forName`, `Class.newInstance`, `Object.equals`) avoids adding any new string/type/method IDs to the original DEX.
   - **Rule B**: Extends animation durations on Xiaomi's zoom dial UI views (`HorizontalZoomView`, `HorizontalScopeZoomView`, `ZoomRatioToggleView`, `ZoomViewMM`) so the ruler dial stays in sync with the lens transition.
4. **Native HyperOS Settings UI Injection (`dex_hook_pref_onresume` + `zoom_ui.dex`)** *(Smooth Edition)*:
   - Appends `bin/zoom_ui.dex` as the next `classesN.dex` (e.g., `classes11.dex`) inside the patched APK.
   - Hooks `CameraPreferenceFragment.onResume()` in-place to call `Class.forName("onResume").newInstance().toString()`, which injects a native HyperOS card into **Camera Settings → General** (supporting both standard `androidx.preference` and R8-obfuscated `DecorView` injection on HyperOS 3/4 Camera 6.6+).

### 3. Smooth Zoom Engine (`src/zoom_ui/onResume.java`)

Inside `zoom_ui.dex`, the default-package class `onResume` powers both the Settings UI and the live `ValueAnimator` runtime hook:
- **Smooth Zoom Toggle (`ON` = `Smooth animation`, `OFF` = `Default animation`)**:
  - **ON (`Smooth animation`)**: Measures the animator's start/end delta, dynamically scales the duration (`clamp(delta / 240, 0.80×..2.20×)` × slider base ms), and applies `PathInterpolator(0.42f, 0f, 0.2f, 1f)`.
  - **OFF (`Default animation`)**: Uses the flat slider duration directly without delta probing and applies `FastOutSlowInInterpolator` (fallback `AccelerateDecelerateInterpolator`).
- **Zoom Animation Speed Slider**: Continuous `160–1000 ms` HyperOS capsule slider with haptic magnetic detents at **Fast (`160 ms`)**, **Balanced (`300 ms`)**, **Smooth (`600 ms`)**, and **Super Smooth (`1000 ms`)**.
- All settings persist in `SharedPreferences` (`peridot_sat_prefs`) and take effect immediately without restarting the camera.

---

## Repository Structure

```text
.
├── src/
│   ├── peridot_patcher.c          # Native ARM64 HAL & universal DEX patcher
│   └── zoom_ui/
│       ├── onResume.java          # HyperOS Smooth Zoom toggle, slider UI & animator engine
│       └── stubs/                 # Minimal androidx.preference compile-time stubs
├── module/                        # Standard Universal Edition (v3.5)
│   ├── bin/peridot_patcher
│   ├── customize.sh
│   ├── module.prop
│   ├── service.sh
│   └── system.prop
└── module_smooth/                 # Smooth Cinema Edition (v3.7)
    ├── bin/peridot_patcher
    ├── bin/zoom_ui.dex
    ├── customize.sh
    ├── module.prop
    ├── service.sh
    └── system.prop
```

---

## Building From Source

### 1. Build `peridot_patcher` (ARM64 Android)
Using Android NDK `aarch64-linux-android29-clang`:
```bash
aarch64-linux-android29-clang -O2 -Wall -Wextra -s -o bin/peridot_patcher src/peridot_patcher.c
```

### 2. Build `zoom_ui.dex` (Smooth Cinema Edition)
Using JDK 17 (`--release 8`) and Android SDK Build-Tools `d8`:
```bash
javac --release 8 -encoding UTF-8 -cp "$ANDROID_HOME/platforms/android-36/android.jar" \
  -d build_zoom_ui/classes \
  src/zoom_ui/onResume.java \
  src/zoom_ui/stubs/androidx/preference/Preference.java \
  src/zoom_ui/stubs/androidx/preference/PreferenceViewHolder.java

rm -rf build_zoom_ui/classes/androidx

d8 --release --min-api 29 \
  --lib "$ANDROID_HOME/platforms/android-36/android.jar" \
  --output build_zoom_ui/dex \
  build_zoom_ui/classes/*.class

cp build_zoom_ui/dex/classes.dex module_smooth/bin/zoom_ui.dex
```

### 3. Package Module ZIP
Zip the contents of `module/` (Standard Edition) or `module_smooth/` (Smooth Cinema Edition) with Unix forward slashes (`/`) and LF line endings on `.sh` / `.prop` files.

---

## Installation

1. Download your preferred edition ZIP from the [Releases](https://github.com/slayedkaito/peridot-native-lens-switching-module/releases) page:
   - `peridot_sat_logical_lens_universal_v3.5.zip` (Standard)
   - `peridot_sat_logical_lens_smooth_edition_v3.7.zip` (Smooth Cinema Edition)
2. Flash the ZIP in **KernelSU / KernelSU-Next / Magisk / APatch**.
3. Reboot your POCO F6.
4. *(Smooth Cinema Edition)* Open **Camera → Settings → General** to configure **Smooth zoom** (`Smooth animation` / `Default animation`) and **Zoom animation speed**.

---

## Credits
- Author: **amiaxf ([slayedkaito](https://github.com/slayedkaito))**
- Target Device: **Xiaomi POCO F6 / Redmi Turbo 3 (`peridot`)**
