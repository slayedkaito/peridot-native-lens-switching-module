#!/system/bin/sh
MODDIR=${0%/*}
PATCHER="$MODDIR/bin/peridot_patcher"

while [ "$(getprop sys.boot_completed)" != "1" ]; do
    sleep 2
done
sleep 3

NEED_RESTART=0

# 1. Fallback ODM mounts if metamodule/mountify did not overlay /odm
if [ ! -f /odm/lib64/camera/components/com.xiaomi.node.smooth_transition.so ] && \
   [ -f "$MODDIR/system/odm/lib64/camera/components/com.xiaomi.node.smooth_transition.so" ]; then
    MNT_COMP=/dev/peridot_cam_comp_mnt
    mkdir -p "$MNT_COMP"
    cp -f "$MODDIR/system/odm/lib64/camera/components/com.xiaomi.node.smooth_transition.so" "$MNT_COMP/"
    chmod 0644 "$MNT_COMP/com.xiaomi.node.smooth_transition.so"
    chcon -R u:object_r:vendor_file:s0 "$MNT_COMP" 2>/dev/null || true
    mount -t overlay overlay -o "ro,lowerdir=$MNT_COMP:/odm/lib64/camera/components" /odm/lib64/camera/components 2>/dev/null && NEED_RESTART=1
fi

for REL in \
    etc/camera/camxoverridesettings.txt \
    etc/camera/mihal_overlap/proj_overlap_config.json \
    lib64/com.qualcomm.mcx.policy.mfl.so \
    lib64/camera/libchxlogicalcameratable.so \
    lib64/libchifeature2.so \
    lib64/hw/com.qti.chi.override.so; do
    SRC="$MODDIR/system/odm/$REL"
    DST="/odm/$REL"
    if [ -f "$SRC" ] && [ -f "$DST" ]; then
        if ! cmp -s "$SRC" "$DST"; then
            mount -o bind "$SRC" "$DST" 2>/dev/null && NEED_RESTART=1
        fi
    fi
done

if [ "$NEED_RESTART" = "1" ]; then
    killall -9 android.hardware.camera.provider-V1-service_64 vendor.qti.camera.provider-service_64 cameraserver 2>/dev/null || true
    sleep 5
fi

# 2. Post-boot universal Xiaomi Camera APK patch & safe bind-mount (stock /product, /data/app, Port ROM, AOSP MiCam)
CAM_APK="$(pm path com.android.camera 2>/dev/null | head -n 1 | sed 's/^package://')"
if [ -n "$CAM_APK" ] && [ -f "$CAM_APK" ]; then
    CAM_DIR="$(dirname "$CAM_APK")"
    mkdir -p "$MODDIR/apk/empty_oat"
    CUR_STAMP="$(stat -c '%s:%Y' "$CAM_APK" 2>/dev/null || ls -l "$CAM_APK")"
    OLD_STAMP="$(cat "$MODDIR/apk/.src_stamp" 2>/dev/null || true)"

    if [ ! -f "$MODDIR/apk/camera_photo_sat.apk" ] || [ "$CUR_STAMP" != "$OLD_STAMP" ]; then
        chmod 0755 "$PATCHER" 2>/dev/null || true
        if "$PATCHER" patch-camera-apk-smooth "$CAM_APK" "$MODDIR/apk/camera_photo_sat.apk.tmp" "$MODDIR/bin/zoom_ui.dex" >/dev/null 2>&1; then
            mv -f "$MODDIR/apk/camera_photo_sat.apk.tmp" "$MODDIR/apk/camera_photo_sat.apk"
            printf '%s\n' "$CUR_STAMP" > "$MODDIR/apk/.src_stamp"
        else
            rm -f "$MODDIR/apk/camera_photo_sat.apk.tmp"
        fi
    fi

    if [ -f "$MODDIR/apk/camera_photo_sat.apk" ]; then
        chmod 0644 "$MODDIR/apk/camera_photo_sat.apk"
        case "$CAM_APK" in
            /data/*)
                chcon u:object_r:apk_data_file:s0 "$MODDIR/apk/camera_photo_sat.apk" 2>/dev/null || true
                chcon -R u:object_r:dalvikcache_data_file:s0 "$MODDIR/apk/empty_oat" 2>/dev/null || true
                ;;
            *)
                chcon u:object_r:system_file:s0 "$MODDIR/apk/camera_photo_sat.apk" 2>/dev/null || true
                chcon -R u:object_r:system_file:s0 "$MODDIR/apk/empty_oat" 2>/dev/null || true
                ;;
        esac
        chmod 0755 "$MODDIR/apk/empty_oat"
        if [ -d "$CAM_DIR/oat/arm64" ]; then
            umount -l "$CAM_DIR/oat/arm64" 2>/dev/null || true
            mount -o bind "$MODDIR/apk/empty_oat" "$CAM_DIR/oat/arm64" 2>/dev/null || true
        fi
        rm -f /data/dalvik-cache/arm64/*MiuiCamera* /data/dalvik-cache/arm64/*com.android.camera* 2>/dev/null || true
        umount -l "$CAM_APK" 2>/dev/null || true
        mount -o bind "$MODDIR/apk/camera_photo_sat.apk" "$CAM_APK" 2>/dev/null || true
        am force-stop com.android.camera 2>/dev/null || true
    fi
fi
