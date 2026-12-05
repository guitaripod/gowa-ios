#!/usr/bin/env bash
# Sign the iPadOS app build-ios.sh made and, given a device, install and start
# it. The entitlements are the ones the development profile grants, so the
# kernel's extended virtual addressing and increased memory limit are signed
# in exactly when the App ID has those capabilities.
#
#   scripts/apple/sign-ios.sh                         # sign only
#   scripts/apple/sign-ios.sh --device <id> [--launch]
#
# .env: IOS_SIGN_IDENTITY (a keychain "Apple Development" identity, name or
# SHA-1) and IOS_PROFILE (the .mobileprovision for com.guitaripod.gowa).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
. "$ROOT/scripts/apple/env.sh"

DEVICE=""
LAUNCH=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --device) DEVICE="$2"; shift 2 ;;
        --launch) LAUNCH=1; shift ;;
        *) echo "unknown argument $1"; exit 2 ;;
    esac
done

APP="$ROOT/build/ios/AscensionRecomp.app"
: "${IOS_SIGN_IDENTITY:?set IOS_SIGN_IDENTITY in .env}"
: "${IOS_PROFILE:?set IOS_PROFILE in .env}"
[[ -d "$APP" ]] || { echo "no $APP: run scripts/apple/build-ios.sh first"; exit 1; }

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
security cms -D -i "$IOS_PROFILE" > "$TMP/profile.plist"
plutil -extract Entitlements xml1 -o "$TMP/entitlements.plist" "$TMP/profile.plist"
bundle_id="$(plutil -extract CFBundleIdentifier raw "$APP/Info.plist")"
app_id="$(plutil -extract application-identifier raw "$TMP/entitlements.plist")"
[[ "$app_id" == *".$bundle_id" ]] || { echo "the profile is for $app_id, the app is $bundle_id"; exit 1; }
plutil -remove keychain-access-groups "$TMP/entitlements.plist" 2>/dev/null || true
for k in com.apple.developer.kernel.extended-virtual-addressing com.apple.developer.kernel.increased-memory-limit; do
    /usr/libexec/PlistBuddy -c "Print :$k" "$TMP/entitlements.plist" >/dev/null 2>&1 \
        && echo "entitlement: $k" || echo "the profile lacks $k (enable it on the App ID, then mint the profile again)"
done

# codesign in the login session: over ssh the login keychain is locked and
# codesign fails with errSecInternalComponent, so the same command runs as a
# one-shot LaunchAgent in the user's GUI session, which has it unlocked.
sign_in_session() {
    local label="com.guitaripod.gowa.sign.$$"
    cat > "$TMP/sign.sh" <<EOS
#!/bin/bash
codesign --force --sign "$IOS_SIGN_IDENTITY" --entitlements "$TMP/entitlements.plist" --timestamp=none \\
    --generate-entitlement-der "$APP" > "$TMP/sign.log" 2>&1
echo \$? > "$TMP/sign.rc"
EOS
    chmod +x "$TMP/sign.sh"
    cat > "$TMP/sign.plist" <<EOS
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$label</string>
<key>ProgramArguments</key><array><string>$TMP/sign.sh</string></array>
<key>RunAtLoad</key><true/>
</dict></plist>
EOS
    launchctl bootstrap "gui/$(id -u)" "$TMP/sign.plist"
    for _ in $(seq 1 120); do [[ -f "$TMP/sign.rc" ]] && break; sleep 0.5; done
    launchctl bootout "gui/$(id -u)/$label" 2>/dev/null || true
    cat "$TMP/sign.log" 2>/dev/null
    [[ "$(cat "$TMP/sign.rc" 2>/dev/null)" == 0 ]]
}

cp "$IOS_PROFILE" "$APP/embedded.mobileprovision"
if security show-keychain-info "$HOME/Library/Keychains/login.keychain-db" >/dev/null 2>&1; then
    codesign --force --sign "$IOS_SIGN_IDENTITY" --entitlements "$TMP/entitlements.plist" --timestamp=none \
        --generate-entitlement-der "$APP"
else
    sign_in_session
fi
codesign --verify --strict "$APP"
echo "signed $APP ($bundle_id)"

[[ -n "$DEVICE" ]] || exit 0
xcrun devicectl device install app --device "$DEVICE" "$APP" > "$TMP/install.log" 2>&1 \
    || { tail -n 20 "$TMP/install.log"; exit 1; }
echo "installed on $DEVICE"
if [[ $LAUNCH == 1 ]]; then
    xcrun devicectl device process launch --device "$DEVICE" --terminate-existing "$bundle_id" > "$TMP/launch.log" 2>&1 \
        || { tail -n 20 "$TMP/launch.log"; exit 1; }
    echo "launched $bundle_id"
fi
