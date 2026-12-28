#!/usr/bin/env bash
# Released packages on a clean emulator. Never attach to a physical device.
set -euo pipefail
[[ "$GITHUB_ACTIONS" = true && "$RUNNER_ENVIRONMENT" = github-hosted && "$ANDROID_SERIAL" = emulator-5554 ]]
[[ "$(adb shell getprop ro.kernel.qemu | tr -d '\r')" = 1 ]]
[[ "$(adb emu avd name | sed -n '1p' | tr -d '\r')" = RDTest ]]
app=dev.kodkalcor.remote
before="$RD_PREVIOUS_ANDROID"
after=$(awk '/^RDUP1 / {print $2}' updates/v1.txt)
for version in "$before" "$after"; do
    [[ "$version" =~ ^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}$ ]]
done
[[ "$before" != "$after" && "$(printf '%s\n' "$after" "$before" | sort -V | head -n1)" = "$before" ]]
base="https://github.com/KodKalcor/Remote-Desktop/releases/download/v$before"
apk="$RUNNER_TEMP/Remote-Desktop-$before-android-arm64.apk"
manifest="$RUNNER_TEMP/previous.updates"
curl -fsSL --retry 2 --max-time 120 --proto '=https' "$base/RemoteDesktop.updates" -o "$manifest"
curl -fsSL --retry 2 --max-time 120 --proto '=https' "$base/$(basename "$apk")" -o "$apk"
pwsh -NoProfile -File ./windows/Verify-Release.ps1 -Version "$before" -Catalog "$manifest" -Path "$apk"
cert=$(tr -d '\r\n' < portable/android/release-cert.sha256)
verify_apk() {
    "$ANDROID_HOME/build-tools/35.0.0/apksigner" verify --print-certs "$1" |
        grep -Fx "Signer #1 certificate SHA-256 digest: $cert"
}
verify_apk "$apk"
adb install "$apk"
adb shell input keyevent KEYCODE_WAKEUP
adb shell wm dismiss-keyguard
# Use Android's normal permission screen for just this application. Do not
# change global installation settings or grant privileges via shell commands.
adb shell am start -W -a android.settings.MANAGE_UNKNOWN_APP_SOURCES -d "package:$app"
sleep 2
adb exec-out screencap -p > screens/android-permission.png
adb shell uiautomator dump /sdcard/installer.xml
adb exec-out cat /sdcard/installer.xml > "$RUNNER_TEMP/installer.xml"
python3 - "$RUNNER_TEMP/installer.xml" <<'PY'
import re, subprocess, sys
import xml.etree.ElementTree as ET
tree = ET.parse(sys.argv[1])
settings = [n for n in tree.iter('node') if n.get('package') == 'com.android.settings']
assert any(n.get('text') == 'Remote Desktop' for n in settings)
# Some Android settings releases use a compound preference with no
# separate Switch element. The labelled row is present in both versions.
row, = [n for n in settings if n.get('text') == 'Allow from this source' and n.get('enabled') == 'true']
x, y, right, bottom = map(int, re.findall(r'\d+', row.get('bounds')))
subprocess.run(['adb', 'shell', 'input', 'tap', str((x+right)//2), str((y+bottom)//2)], check=True)
PY
sleep 1
adb shell appops get "$app" REQUEST_INSTALL_PACKAGES | grep 'allow'
adb shell input keyevent KEYCODE_BACK
adb shell am start -W -n "$app/.DesktopActivity"
for n in {1..35}; do
    sleep 2
    version=$(adb shell dumpsys package "$app" | tr -d '\r' | awk -F= '/versionName=/ && !found {print $2; found=1}')
    if [[ "$version" = "$after" ]]; then break; fi
    if [[ "$n" = 10 ]]; then adb exec-out screencap -p > screens/android-installing.png; fi
done
if [[ "$version" != "$after" ]]; then
    adb exec-out screencap -p > screens/android-result.png
    adb logcat -d -s RDUpdate:I
    echo "Expected $after, installed $version"
    exit 1
fi
path=$(adb shell pm path "$app" | tr -d '\r' | sed -n 's/^package:\(.*\/base.apk\)$/\1/p')
[[ "$path" = /data/app/*/base.apk ]]
apk="$RUNNER_TEMP/Remote-Desktop-$after-android-arm64.apk"
adb pull "$path" "$apk"
verify_apk "$apk"
pwsh -NoProfile -File ./windows/Verify-Release.ps1 -Version "$after" -Catalog updates/v1.txt -Path "$apk"
# PackageManager can already report the new APK while Launcher is still
# closing the previous task. Wait for the activity, not just its process.
open_updated_app(){
    for attempt in 1 2 3; do
        adb shell am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER -n "$app/.DesktopActivity"
        for n in {1..10}; do
            sleep 1
            if adb shell dumpsys activity activities | grep 'topResumedActivity=' | grep -F "$app/.DesktopActivity"; then
                adb shell pidof "$app" && return 0
            fi
        done
    done
    adb logcat -d -s RDUpdate:I AndroidRuntime:E
    adb exec-out screencap -p > screens/android-result.png
    return 1
}
open_updated_app
if [[ "$after" != 0.* ]]; then
    for n in {1..15}; do
        if adb logcat -d -s RDUpdate:I | grep -F "Installed release $after" >/dev/null; then break; fi
        sleep 1
    done
fi
sleep 2
adb exec-out screencap -p > screens/android-ready.png
if [[ "$after" != 0.* ]]; then
    adb logcat -d -s RDUpdate:I
    adb logcat -d -s RDUpdate:I | grep -F "Installed release $after"
    adb shell am force-stop "$app"
    open_updated_app
    sleep 5
    adb shell pidof "$app"
    adb exec-out screencap -p > screens/android-reopened.png
    test "$(adb logcat -d -s RDUpdate:I | grep -cF "Installed release $after")" -eq 1
fi
echo "Verified signed Android app upgrade $before to $after"
