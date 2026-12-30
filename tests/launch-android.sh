#!/usr/bin/env bash
# The emulator is created inside a fresh GitHub-hosted runner. Its disposable
# signing key is never used to publish packages.
set -euo pipefail
[[ "$GITHUB_ACTIONS" = true && "$RUNNER_ENVIRONMENT" = github-hosted && "$(uname -s)" = Linux && -e /dev/kvm ]]
mkdir screens
sdk="$ANDROID_HOME/cmdline-tools/latest/bin"
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"
image='system-images;android-35;google_apis;x86_64'
"$sdk/sdkmanager" --install emulator platform-tools 'build-tools;35.0.0' "$image"
export ANDROID_USER_HOME="$RUNNER_TEMP/rd-android"
export ANDROID_EMULATOR_HOME="$ANDROID_USER_HOME"
export ANDROID_AVD_HOME="$ANDROID_USER_HOME/avd"
mkdir -p "$ANDROID_AVD_HOME"
printf 'no\n' | "$sdk/avdmanager" create avd --name RDTest --package "$image" --device pixel_6
if [[ ! -f "$ANDROID_AVD_HOME/RDTest.ini" ]]; then
    avd=$(find "$HOME" "$RUNNER_TEMP" -name RDTest.ini -type f -print -quit)
    [[ -n "$avd" ]]
    export ANDROID_AVD_HOME="$(dirname "$avd")"
fi
emulator -list-avds | grep -Fx RDTest
if [[ ! -w /dev/kvm ]]; then sudo chgrp "$(id -gn)" /dev/kvm; sudo chmod g+rw /dev/kvm; fi
export ANDROID_SERIAL=emulator-5554
# A loopback systemd-resolved stub on the runner is not the emulator's resolver.
dns=()
if [[ -r /run/systemd/resolve/resolv.conf ]]; then
    upstream=$(awk '$1=="nameserver" && $2 ~ /^[0-9.]+$/ && $2 !~ /^127\./ {print $2}' /run/systemd/resolve/resolv.conf | sed -n '1,3p' | paste -sd, -)
    if [[ -n "$upstream" ]]; then dns=(-dns-server "$upstream"); fi
fi
emulator @RDTest "${dns[@]}" -port 5554 -no-window -no-audio -no-snapshot -no-boot-anim -gpu swiftshader_indirect -camera-back none -camera-front none > "$RUNNER_TEMP/emulator.log" 2>&1 &
emulator_pid=$!
trap 'adb emu kill || true' EXIT
for n in {1..120}; do
    kill -0 "$emulator_pid" || { tail -30 "$RUNNER_TEMP/emulator.log"; exit 1; }
    boot=$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r' || true)
    [[ "$boot" != 1 ]] || break
    sleep 3
done
[[ "$boot" = 1 ]]
for n in {1..25}; do
    if adb shell dumpsys connectivity | grep -F VALIDATED >/dev/null; then break; fi
    sleep 2
done
abi=$(adb shell getprop ro.product.cpu.abilist)
echo "Device ABIs $abi"
[[ "$abi" = *arm64-v8a* ]]
if [[ -n "${RD_PREVIOUS_ANDROID:-}" ]]; then
    bash tests/upgrade-android.sh
    exit 0
fi
keytool -genkeypair -keystore "$RUNNER_TEMP/test-keystore" -storepass changeme -keypass changeme \
  -keyalg RSA -keysize 2048 -alias emulator -dname 'CN=Emulator Test' -validity 1
"$ANDROID_HOME/build-tools/35.0.0/apksigner" sign --ks "$RUNNER_TEMP/test-keystore" --ks-pass pass:changeme \
    --out "$RUNNER_TEMP/emulator.apk" pkg/*-unsigned.apk
adb install "$RUNNER_TEMP/emulator.apk"
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard
app=dev.kodkalcor.remote
adb shell am start -W -n "$app/.DesktopActivity"
sleep 10
check_app(){
    for _ in {1..15}; do
        if adb shell pidof "$app" >/dev/null &&
           adb shell dumpsys activity activities | grep -F "$app/.DesktopActivity" | grep -i resumed; then
            return
        fi
        sleep 1
    done
    adb exec-out screencap -p > screens/android-failure.png
    adb shell dumpsys window | grep -E 'mCurrentFocus|mFocusedApp' || true
    adb logcat -d -b crash | tail -40
    exit 1
}
check_app
for n in {1..40}; do
    if adb logcat -d -s RDUpdate:I | grep -E 'Channel result [01]' >/dev/null; then break; fi
    sleep 2
done
adb exec-out screencap -p > screens/android-home.png
read -r width top < <(java -Djava.awt.headless=true tests/AndroidLayout.java screens/android-home.png)
tap(){
    adb shell input tap "$(($1*width/400))" "$(($2*width/400+top))"
    sleep 1
}
tap 29 31
adb exec-out screencap -p > screens/android-menu.png
if cmp -s screens/android-home.png screens/android-menu.png; then
    echo "The tap on the menu left the home screen unchanged"
    exit 1
fi
tap 122 372
adb exec-out screencap -p > screens/android-settings.png
tap 111 330
adb exec-out screencap -p > screens/android-access.png
tap 29 31
tap 29 31
tap 122 372
tap 280 333
adb exec-out screencap -p > screens/android-updates.png
tap 238 404
sleep 5
adb exec-out screencap -p > screens/android-checked.png
adb logcat -d -s RDUpdate:I
test "$(adb logcat -d -s RDUpdate:I | grep -cE 'Channel result [01]')" -ge 2
check_app
adb shell am force-stop "$app"
# A display cutout overlay replaces Android resources. Apply it while the
# app is stopped so it cannot interrupt a session by recreating the Activity.
cutout=com.android.internal.display.cutout.emulation.tall
if adb shell cmd overlay list | grep -F "$cutout" >/dev/null; then
    adb shell cmd overlay enable-exclusive --category "$cutout"
    sleep 3
fi
adb shell am start -W -n "$app/.DesktopActivity"
check_app
sleep 5
adb exec-out screencap -p > screens/android-cutout.png
# Keep the same activity alive across landscape left, right and portrait.
for rotation in 1 3 0; do
    adb shell wm user-rotation lock "$rotation"
    sleep 3
    check_app
    shot="screens/android-rotation-$rotation.png"
    adb exec-out screencap -p > "$shot"
    python3 - "$shot" "$rotation" <<'PY'
import struct, sys
with open(sys.argv[1], 'rb') as image:
    width, height = struct.unpack('>II', image.read(24)[16:])
assert (width > height) == (sys.argv[2] != '0'), (width, height)
PY
done
adb shell am force-stop "$app"
