#!/bin/bash
# Signs, packages and notarizes the macOS VST3, Audio Unit and standalone app.
# WRITTEN, NEVER RUN: no Mac or certificate was available. See ../README.md.
set -euo pipefail

build_dir="" version="" app_identity="" installer_identity="" notary_profile="" output="dist" development=0
while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir)          build_dir="$2"; shift 2 ;;
        --version)            version="$2"; shift 2 ;;
        --app-identity)       app_identity="$2"; shift 2 ;;
        --installer-identity) installer_identity="$2"; shift 2 ;;
        --notary-profile)     notary_profile="$2"; shift 2 ;;
        --output)             output="$2"; shift 2 ;;
        --development)        development=1; shift ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done
[ -n "$build_dir" ] && [ -n "$version" ] || { echo "Give --build-dir and --version." >&2; exit 2; }
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "Version must look like 1.0.0." >&2; exit 2; }

root="$(cd "$(dirname "$0")/../.." && pwd)"
read_identity() {
    local value
    value="$(sed -n "s/^[[:space:]]*set[[:space:]]*([[:space:]]*$1[[:space:]]*\"\([^\"]*\)\".*/\1/p" "$root/cmake/Identity.cmake")"
    [ -n "$value" ] || { echo "$1 is not set in cmake/Identity.cmake" >&2; exit 2; }
    printf '%s' "$value"
}
product="$(read_identity SYNTH_PRODUCT_NAME)"
company="$(read_identity SYNTH_COMPANY_NAME)"
bundle_id="$(read_identity SYNTH_BUNDLE_ID)"
code="$(read_identity SYNTH_PLUGIN_CODE)"
maker="$(read_identity SYNTH_MANUFACTURER_CODE)"

if [ "$company" = "DevVendor" ] || [ "$maker" = "Devv" ] || [ "$code" = "Sy01" ] \
   || printf '%s' "$product" | grep -qi moog; then
    if [ "$development" -ne 1 ]; then
        echo "The name, company or codes are not settled (D101, D120). Use --development only to test this script." >&2
        exit 1
    fi
fi
if [ "$development" -ne 1 ]; then
    [ -n "$app_identity" ] && [ -n "$installer_identity" ] && [ -n "$notary_profile" ] \
        || { echo "A release needs --app-identity, --installer-identity and --notary-profile." >&2; exit 2; }
fi

artefacts="$(cd "$build_dir" && pwd)/plugin/SynthPlugin_artefacts/Release"
vst3="$artefacts/VST3/$product.vst3"
au="$artefacts/AU/$product.component"
app="$artefacts/Standalone/$product.app"
for bundle in "$vst3" "$au" "$app"; do
    [ -d "$bundle" ] || { echo "Not built: $bundle" >&2; exit 1; }
    architectures="$(lipo -archs "$bundle/Contents/MacOS/$product")"
    case "$architectures" in
        *x86_64*arm64*|*arm64*x86_64*) ;;
        *) echo "Not universal ($architectures): $bundle" >&2; exit 1 ;;
    esac
done

stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/root/Library/Audio/Plug-Ins/VST3" "$stage/root/Library/Audio/Plug-Ins/Components" "$stage/root/Applications"
ditto "$vst3" "$stage/root/Library/Audio/Plug-Ins/VST3/$product.vst3"
ditto "$au" "$stage/root/Library/Audio/Plug-Ins/Components/$product.component"
ditto "$app" "$stage/root/Applications/$product.app"

if [ "$development" -ne 1 ]; then
    for bundle in "$stage/root/Library/Audio/Plug-Ins/VST3/$product.vst3" \
                  "$stage/root/Library/Audio/Plug-Ins/Components/$product.component" \
                  "$stage/root/Applications/$product.app"; do
        codesign --force --options runtime --timestamp --sign "$app_identity" "$bundle"
        codesign --verify --deep --strict --verbose=2 "$bundle"
    done
fi

mkdir -p "$output"
name="$product-$version-macos-universal"
[ "$development" -eq 1 ] && name="$name-DEVELOPMENT-UNSIGNED"
package="$output/$name.pkg"

# Stop the installer from "relocating" the app to wherever an older copy sits.
pkgbuild --analyze --root "$stage/root" "$stage/components.plist"
index=0
while /usr/libexec/PlistBuddy -c "Print :$index" "$stage/components.plist" >/dev/null 2>&1; do
    /usr/libexec/PlistBuddy -c "Set :$index:BundleIsRelocatable false" "$stage/components.plist" || true
    index=$((index + 1))
done
pkgbuild --root "$stage/root" --component-plist "$stage/components.plist" --identifier "$bundle_id.pkg" \
    --version "$version" --install-location / "$stage/unsigned.pkg"

if [ "$development" -eq 1 ]; then
    cp "$stage/unsigned.pkg" "$package"
else
    productsign --timestamp --sign "$installer_identity" "$stage/unsigned.pkg" "$package"
    result="$(xcrun notarytool submit "$package" --keychain-profile "$notary_profile" --wait --output-format json)"
    echo "$result"
    printf '%s' "$result" | grep -Eq '"status"[[:space:]]*:[[:space:]]*"Accepted"' \
        || { echo "Notarization was not accepted. See: xcrun notarytool log <id>" >&2; exit 1; }
    xcrun stapler staple "$package"
    xcrun stapler validate "$package"
    pkgutil --check-signature "$package"
    spctl --assess --type install --verbose "$package"
fi
shasum -a 256 "$package"
echo "Made $package. Now test it on a clean machine."
