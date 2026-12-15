#!/bin/bash
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 ]]; then
    echo "用法：$0 <BeecordStudio.app> <Developer ID Application 身份> [entitlements]" >&2
    exit 2
fi

APP_PATH="$1"
IDENTITY="$2"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENTITLEMENTS="${3:-$(dirname "$SCRIPT_DIR")/apps/mac/BeecordStudio/BeecordStudio.entitlements}"
FRAMEWORK="$APP_PATH/Contents/Frameworks/Sparkle.framework"
SIGN_PATHS=(
    "$APP_PATH/Contents/Frameworks/libbeecord_asr.dylib"
    "$APP_PATH/Contents/Frameworks/libsherpa-onnx-c-api.dylib"
    "$APP_PATH/Contents/Frameworks/libonnxruntime.dylib"
    "$FRAMEWORK/Versions/B/XPCServices/Installer.xpc"
    "$FRAMEWORK/Versions/B/XPCServices/Downloader.xpc"
    "$FRAMEWORK/Versions/B/Autoupdate"
    "$FRAMEWORK/Versions/B/Updater.app"
    "$FRAMEWORK"
)

for path in "${SIGN_PATHS[@]}"; do
    test -e "$path"
    codesign --force --options runtime --timestamp --sign "$IDENTITY" "$path"
    codesign --verify --strict --verbose=2 "$path"
done

test -f "$ENTITLEMENTS"
BUNDLE_ID="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$APP_PATH/Contents/Info.plist")"
EXPANDED_ENTITLEMENTS="$APP_PATH.code-signing.entitlements"
cp "$ENTITLEMENTS" "$EXPANDED_ENTITLEMENTS"
trap 'rm -f "$EXPANDED_ENTITLEMENTS"' EXIT
/usr/libexec/PlistBuddy -c "Set :com.apple.security.temporary-exception.mach-lookup.global-name:0 ${BUNDLE_ID}-spks" "$EXPANDED_ENTITLEMENTS"
/usr/libexec/PlistBuddy -c "Set :com.apple.security.temporary-exception.mach-lookup.global-name:1 ${BUNDLE_ID}-spki" "$EXPANDED_ENTITLEMENTS"
codesign --force --options runtime --timestamp \
    --entitlements "$EXPANDED_ENTITLEMENTS" --sign "$IDENTITY" "$APP_PATH"
codesign --verify --deep --strict --verbose=2 "$APP_PATH"
SIGNED_ENTITLEMENTS="$(codesign --display --entitlements :- "$APP_PATH")"
[[ "$SIGNED_ENTITLEMENTS" == *"<string>${BUNDLE_ID}-spks</string>"* ]]
[[ "$SIGNED_ENTITLEMENTS" == *"<string>${BUNDLE_ID}-spki</string>"* ]]
codesign --display --verbose=4 "$APP_PATH"
