#!/usr/bin/env bash
set -euo pipefail
[[ "$GITHUB_ACTIONS" = true && "$RUNNER_ENVIRONMENT" = github-hosted && "$(uname -s)" = Darwin ]]
mkdir screens
if [[ "$(uname -m)" = arm64 ]]; then ditto -x -k pkg/*-ios-simulator-arm64.zip pkg; fi
lipo pkg/RemoteDesktop.app/RemoteDesktop -verify_arch "$(uname -m)"
id=$(xcrun simctl list -j devices available | python3 -c '
import json,sys
devices=json.load(sys.stdin)["devices"]
for os in reversed(list(devices)):
    if ".iOS-" not in os: continue
    for phone in devices[os]:
        if phone["name"].startswith("iPhone") and phone["state"]=="Shutdown":
            print(phone["udid"])
            raise SystemExit(0)
raise SystemExit("No iOS simulator available")
')
xcrun simctl boot "$id"
trap 'xcrun simctl shutdown "$id" || true' EXIT
xcrun simctl bootstatus "$id" -b
xcrun simctl install "$id" pkg/RemoteDesktop.app
app=dev.kodkalcor.remote
launch=$(xcrun simctl launch "$id" "$app")
echo "$launch"
pid=$(echo "$launch" | awk '{print $NF}')
[[ "$pid" =~ ^[0-9]+$ ]]
sleep 6
xcrun simctl io "$id" screenshot screens/ios-home.png
kill -0 "$pid"
xcrun simctl terminate "$id" "$app"
xcrun simctl launch "$id" "$app"
sleep 4
xcrun simctl terminate "$id" "$app"
