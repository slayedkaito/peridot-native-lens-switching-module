#!/system/bin/sh
ui_print " "
ui_print "  (✿◠‿◠) hihi hellooo cutie~"
ui_print "  (づ｡◕‿‿◕｡)づ installing POCO F6 SAT Logical Lens (Smooth Cinema Edition) for u~"
ui_print "  made with love by: amiaxf (slayedkaito) (｡•̀ᴗ-)✧"
ui_print " "

DEV="$(getprop ro.product.device)"
VDEV="$(getprop ro.product.vendor.device)"
if [ "$DEV" != "peridot" ] && [ "$VDEV" != "peridot" ]; then
    ui_print "  (╥﹏╥) aww sowwy, this module is only for POCO F6 (peridot)~"
    ui_print "  detected device: $DEV ($VDEV)"
    abort "Unsupported device"
fi

# Pre-check: Detect OS / ROM & Xiaomi Camera availability + version
AND_VER="$(getprop ro.build.version.release)"
OS_NAME="$(getprop ro.mi.os.version.name)"
OS_INC="$(getprop ro.mi.os.version.incremental)"
MIUI_VER="$(getprop ro.miui.ui.version.name)"
MOD_DEV="$(getprop ro.product.mod_device)"
if [ -n "$OS_NAME" ]; then
    ROM_INFO="HyperOS $OS_NAME ($OS_INC) | Android $AND_VER"
elif [ -n "$MIUI_VER" ]; then
    ROM_INFO="MIUI $MIUI_VER | Android $AND_VER"
else
    ROM_DESC="$(getprop ro.build.display.id)"
    ROM_INFO="AOSP / Custom ROM ($ROM_DESC) | Android $AND_VER"
fi

CAM_APK="$(pm path com.android.camera 2>/dev/null | head -n 1 | sed 's/^package://')"
CAM_VER="$(dumpsys package com.android.camera 2>/dev/null | grep -m1 'versionName=' | sed 's/.*versionName=//' | tr -d '\r ')"
if [ -n "$CAM_APK" ] && [ -f "$CAM_APK" ]; then
    case "$CAM_APK" in
        /data/*) CAM_SRC="Updated / Leica (/data/app)" ;;
        *)       CAM_SRC="System ($CAM_APK)" ;;
    esac
    CAM_INFO="Found! v${CAM_VER:-unknown} [$CAM_SRC]"
else
    CAM_INFO="Not installed (HAL-only mode~)"
fi

ui_print "  (｡･ω･｡)ﾉ checking your cutie phone first..."
ui_print "   - Device : POCO F6 ($DEV)${MOD_DEV:+ [$MOD_DEV]}"
ui_print "   - OS/ROM : $ROM_INFO"
ui_print "   - MiCam  : $CAM_INFO"
ui_print " "

PATCHER="$MODPATH/bin/peridot_patcher"
chmod 0755 "$PATCHER"

mkdir -p "$MODPATH/system/odm/etc/camera/mihal_overlap"
mkdir -p "$MODPATH/system/odm/lib64/camera/components"
mkdir -p "$MODPATH/system/odm/lib64/hw"
mkdir -p "$MODPATH/apk/empty_oat"

ui_print "  (˶ᵔ ᵕ ᵔ˶) hold on a sec~ patching your ROM's camera HAL files..."

# 1. camxoverridesettings.txt
if [ -f /odm/etc/camera/camxoverridesettings.txt ]; then
    "$PATCHER" patch-camx-smooth /odm/etc/camera/camxoverridesettings.txt "$MODPATH/system/odm/etc/camera/camxoverridesettings.txt" || abort "Failed to patch camxoverridesettings.txt"
else
    abort "/odm/etc/camera/camxoverridesettings.txt not found!"
fi

# 2. proj_overlap_config.json (add 2560x1920)
if [ -f /odm/etc/camera/mihal_overlap/proj_overlap_config.json ]; then
    "$PATCHER" patch-overlap /odm/etc/camera/mihal_overlap/proj_overlap_config.json "$MODPATH/system/odm/etc/camera/mihal_overlap/proj_overlap_config.json" || abort "Failed to patch proj_overlap_config.json"
fi

# 3. libchifeature2.so & com.qti.chi.override.so (AnchorSync Bad dimensions fix)
if [ -f /odm/lib64/libchifeature2.so ]; then
    "$PATCHER" patch-anchorsync /odm/lib64/libchifeature2.so "$MODPATH/system/odm/lib64/libchifeature2.so" || abort "Failed to patch libchifeature2.so"
fi
if [ -f /odm/lib64/hw/com.qti.chi.override.so ]; then
    "$PATCHER" patch-anchorsync /odm/lib64/hw/com.qti.chi.override.so "$MODPATH/system/odm/lib64/hw/com.qti.chi.override.so" || abort "Failed to patch com.qti.chi.override.so"
fi

# 4. libchxlogicalcameratable.so (roleId 60 -> {63, 62})
if [ -f /odm/lib64/camera/libchxlogicalcameratable.so ]; then
    "$PATCHER" patch-logtable /odm/lib64/camera/libchxlogicalcameratable.so "$MODPATH/system/odm/lib64/camera/libchxlogicalcameratable.so" || abort "Failed to patch libchxlogicalcameratable.so"
fi

# 5. com.xiaomi.node.smooth_transition.so (from ROM's own dummysat.so)
if [ -f /odm/lib64/camera/components/com.qti.node.dummysat.so ]; then
    cp -f /odm/lib64/camera/components/com.qti.node.dummysat.so "$MODPATH/system/odm/lib64/camera/components/com.xiaomi.node.smooth_transition.so"
else
    abort "/odm/lib64/camera/components/com.qti.node.dummysat.so not found!"
fi

# 5b. com.qualcomm.mcx.policy.mfl.so (fix initial 1x solid-color glitch by priming cam2 on frames 0..3)
if [ -f /odm/lib64/com.qualcomm.mcx.policy.mfl.so ]; then
    if "$PATCHER" patch-mfl-prime /odm/lib64/com.qualcomm.mcx.policy.mfl.so "$MODPATH/system/odm/lib64/com.qualcomm.mcx.policy.mfl.so"; then
        ui_print "  (ﾉ◕ヮ◕)ﾉ*:・ﾟ✧ applied 1x cold-start glitch fix~"
    else
        ui_print "  (・_・;) skipped optional 1x cold-start fix (pattern mismatch)"
        rm -f "$MODPATH/system/odm/lib64/com.qualcomm.mcx.policy.mfl.so"
    fi
fi

# 6. Auto-patch installed Xiaomi Camera APK (universal across all versions!)
ui_print "  (・ω・)ﾉ searching & patching your Xiaomi Camera app..."
CAM_APK="$(pm path com.android.camera 2>/dev/null | head -n 1 | sed 's/^package://')"
if [ -n "$CAM_APK" ] && [ -f "$CAM_APK" ]; then
    # Unmount any previous module bind-mount so we always patch the clean original APK
    umount -l "$CAM_APK" 2>/dev/null || true
    if "$PATCHER" patch-camera-apk-smooth "$CAM_APK" "$MODPATH/apk/camera_photo_sat.apk" "$MODPATH/bin/zoom_ui.dex"; then
        stat -c '%s:%Y' "$CAM_APK" > "$MODPATH/apk/.src_stamp" 2>/dev/null || ls -l "$CAM_APK" > "$MODPATH/apk/.src_stamp"
        ui_print "  (ﾉ◕ヮ◕)ﾉ*:・ﾟ✧ yayy~ Photo SAT + silky smooth cinema zoom applied to your camera!"
    else
        ui_print "  (・_・;) couldn't patch camera right now, will retry on boot~"
    fi
else
    ui_print "  (｡•́︿•̀｡) camera app not found yet, will auto-patch on boot~"
fi

ui_print "  (っ˘ω˘ς) setting permissions & SELinux contexts nice and tidy..."
set_perm_recursive "$MODPATH/system/odm/etc" 0 0 0755 0644 u:object_r:vendor_configs_file:s0
set_perm_recursive "$MODPATH/system/odm/lib64" 0 0 0755 0644 u:object_r:vendor_file:s0
chcon u:object_r:vendor_file:s0 "$MODPATH/system" "$MODPATH/system/odm" 2>/dev/null || true

if [ -f "$MODPATH/apk/camera_photo_sat.apk" ]; then
    chmod 0644 "$MODPATH/apk/camera_photo_sat.apk"
    chcon u:object_r:apk_data_file:s0 "$MODPATH/apk/camera_photo_sat.apk" 2>/dev/null || true
fi
chmod 0755 "$MODPATH/apk" "$MODPATH/apk/empty_oat" "$MODPATH/bin" "$MODPATH/bin/peridot_patcher" "$MODPATH/service.sh" 2>/dev/null || true
chcon -R u:object_r:dalvikcache_data_file:s0 "$MODPATH/apk/empty_oat" 2>/dev/null || true

ui_print " "
ui_print "  (≧◡≦) ♡ all doneee~!!"
ui_print "  don't forget to reboot so your 0.6x <-> 1x <-> 2x lens feels silky smooth~ (づ￣ ³￣)づ"
ui_print " "
