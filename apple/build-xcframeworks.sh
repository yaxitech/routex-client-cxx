#!/usr/bin/env bash
# Builds the static and the dynamic XCFramework, zipped for the Swift package, with
# their SwiftPM checksums in checksums.txt. Needs macOS with Xcode.
#
# Usage: build-xcframeworks.sh [output directory, default apple/build]
#
# YAXI_LIB_DIR holds the Rust static library per target, as
# <rust target>/libroutex_client_cxx.a, built for iOS and Mac Catalyst 15 and
# macOS 12 with line tables (see README.md).
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$root/apple/build}
# -debug-symbols needs an absolute path
mkdir -p "$out"
out=$(cd "$out" && pwd -P)
work="$out/work"

if [ -z "${YAXI_LIB_DIR:-}" ]; then
    echo "error: YAXI_LIB_DIR is unset" >&2
    exit 1
fi

version=$(sed -nE 's/^version = "(.*)"/\1/p' "$root/Cargo.toml" | head -n 1)
# Bundle versions are numeric only
bundle_version=${version%%-*}
ios_version=15.0
macos_version=12.0

# The system libraries the archive needs, as Package.swift declares them for the
# static product. The dynamic library fails to link if one is missing.
# shellcheck disable=SC2207 # one word per argument
system_libs=($(sed -nE \
    -e 's/.*\.linkedFramework\("([^"]+)"\).*/-framework \1/p' \
    -e 's/.*\.linkedLibrary\("([^"]+)"\).*/-l\1/p' \
    "$root/Package.swift"))

slices=(ios-arm64 ios-arm64_x86_64-simulator ios-arm64_x86_64-maccatalyst macos-arm64_x86_64)

# macOS ships bash 3.2, without associative arrays
slice_sdk() {
    case $1 in
        ios-arm64) echo iphoneos ;;
        *-simulator) echo iphonesimulator ;;
        *) echo macosx ;;
    esac
}

# <rust target>:<clang target> per architecture
slice_targets() {
    local ios=$ios_version macos=$macos_version
    case $1 in
        ios-arm64) echo "aarch64-apple-ios:arm64-apple-ios$ios" ;;
        *-simulator) echo "aarch64-apple-ios-sim:arm64-apple-ios$ios-simulator x86_64-apple-ios:x86_64-apple-ios$ios-simulator" ;;
        *-maccatalyst) echo "aarch64-apple-ios-macabi:arm64-apple-ios$ios-macabi x86_64-apple-ios-macabi:x86_64-apple-ios$ios-macabi" ;;
        macos-*) echo "aarch64-apple-darwin:arm64-apple-macos$macos x86_64-apple-darwin:x86_64-apple-macos$macos" ;;
    esac
}

info_plist() {
    local platform=$1
    cat <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>en</string>
    <key>CFBundleExecutable</key>
    <string>yaxi</string>
    <key>CFBundleIdentifier</key>
    <string>tech.yaxi.routex-client-cxx</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>yaxi</string>
    <key>CFBundlePackageType</key>
    <string>FMWK</string>
    <key>CFBundleShortVersionString</key>
    <string>$bundle_version</string>
    <key>CFBundleVersion</key>
    <string>$bundle_version</string>
    <key>CFBundleSupportedPlatforms</key>
    <array>
        <string>$platform</string>
    </array>
EOF
    case $platform in
        MacOSX) printf '    <key>LSMinimumSystemVersion</key>\n    <string>%s</string>\n' "$macos_version" ;;
        *) printf '    <key>MinimumOSVersion</key>\n    <string>%s</string>\n' "$ios_version" ;;
    esac
    printf '</dict>\n</plist>\n'
}

# A C++ header: the module is only importable with C++ interoperability enabled.
library_modulemap='module yaxi {
    requires cplusplus17
    header "routex-client.h"
    export *
}'
framework_modulemap='framework module yaxi {
    requires cplusplus17
    umbrella header "routex-client.h"
    export *
}'

rm -rf "$out"
mkdir -p "$work"

static_args=()
dynamic_args=()
for slice in "${slices[@]}"; do
    sdk=$(slice_sdk "$slice")
    sysroot=$(xcrun --sdk "$sdk" --show-sdk-path)
    dir="$work/$slice"
    mkdir -p "$dir/static/Headers/yaxi"

    case $slice in
        ios-arm64) platform=iPhoneOS deep=false ;;
        *-simulator) platform=iPhoneSimulator deep=false ;;
        *) platform=MacOSX deep=true ;;
    esac
    if $deep; then
        fw_rel=Versions/A
        install_name=@rpath/yaxi.framework/Versions/A/yaxi
    else
        fw_rel=.
        install_name=@rpath/yaxi.framework/yaxi
    fi
    fw="$dir/dynamic/yaxi.framework"
    mkdir -p "$fw/$fw_rel/Headers" "$fw/$fw_rel/Modules"

    archives=()
    dylibs=()
    for pair in $(slice_targets "$slice"); do
        rust_target=${pair%%:*}
        clang_target=${pair#*:}
        archive="$YAXI_LIB_DIR/$rust_target/libroutex_client_cxx.a"
        if [ ! -f "$archive" ]; then
            echo "error: no Rust static library for $rust_target: $archive" >&2
            exit 1
        fi
        archives+=("$archive")

        # Exports only the yaxi namespace; dead stripping drops what it does not reach.
        dylib="$work/$rust_target.dylib"
        xcrun --sdk "$sdk" clang++ \
            -target "$clang_target" -isysroot "$sysroot" -dynamiclib \
            -o "$dylib" -install_name "$install_name" \
            -current_version "$bundle_version" -compatibility_version "$bundle_version" \
            -Wl,-force_load,"$archive" -Wl,-dead_strip \
            -Wl,-exported_symbols_list,"$root/apple/exported-symbols.txt" \
            "${system_libs[@]}"
        dylibs+=("$dylib")
    done

    xcrun lipo -create "${archives[@]}" -output "$dir/static/libroutex_client_cxx.a"
    cp "$root/include/yaxi/routex-client.h" "$dir/static/Headers/yaxi/"
    echo "$library_modulemap" > "$dir/static/Headers/yaxi/module.modulemap"
    static_args+=(-library "$dir/static/libroutex_client_cxx.a" -headers "$dir/static/Headers")

    xcrun lipo -create "${dylibs[@]}" -output "$fw/$fw_rel/yaxi"
    xcrun dsymutil "$fw/$fw_rel/yaxi" -o "$dir/dynamic/yaxi.framework.dSYM"
    # The dSYM holds the debug map now, the UUIDs it is matched by stay.
    xcrun strip -x "$fw/$fw_rel/yaxi"
    cp "$root/include/yaxi/routex-client.h" "$fw/$fw_rel/Headers/"
    echo "$framework_modulemap" > "$fw/$fw_rel/Modules/module.modulemap"
    if $deep; then
        mkdir -p "$fw/Versions/A/Resources"
        info_plist "$platform" > "$fw/Versions/A/Resources/Info.plist"
        ln -s A "$fw/Versions/Current"
        for entry in yaxi Headers Modules Resources; do
            ln -s "Versions/Current/$entry" "$fw/$entry"
        done
    else
        info_plist "$platform" > "$fw/Info.plist"
    fi
    dynamic_args+=(-framework "$fw" -debug-symbols "$dir/dynamic/yaxi.framework.dSYM")
done

xcodebuild -create-xcframework "${static_args[@]}" -output "$out/RoutexClientCxxStatic.xcframework"
xcodebuild -create-xcframework "${dynamic_args[@]}" -output "$out/RoutexClientCxxDynamic.xcframework"

cd "$out"
for name in RoutexClientCxxStatic RoutexClientCxxDynamic; do
    ditto -c -k --sequesterRsrc --keepParent "$name.xcframework" "$name.xcframework.zip"
    # SwiftPM's checksum is the SHA-256 of the archive
    echo "$name $(shasum -a 256 "$name.xcframework.zip" | cut -d ' ' -f 1)" >> checksums.txt
done
cat checksums.txt

rm -r "$work"
