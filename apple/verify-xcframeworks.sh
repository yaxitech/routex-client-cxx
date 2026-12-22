#!/usr/bin/env bash
# Checks the XCFrameworks apple/build-xcframeworks.sh produced: slices, architectures
# and platforms, debug info, the dynamic library's exports, install name and
# dependencies, the dSYMs and the module maps.
#
# Usage: verify-xcframeworks.sh [build directory, default apple/build]
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
build=${1:-$root/apple/build}
failed=0
module_cache=$(mktemp -d)
trap 'rm -rf "$module_cache"' EXIT

fail() {
    echo "::error::$*"
    failed=1
}

# Not grep -q: it stops reading at the first match, and the writer dies of SIGPIPE,
# which fails the pipeline.
contains() {
    grep -e "$1" > /dev/null
}

slices="ios-arm64 ios-arm64_x86_64-maccatalyst ios-arm64_x86_64-simulator macos-arm64_x86_64"

# LC_BUILD_VERSION platform numbers
slice_platform() {
    case $1 in
        ios-arm64) echo 2 ;;
        *-simulator) echo 7 ;;
        *-maccatalyst) echo 6 ;;
        macos-*) echo 1 ;;
    esac
}

# Deployment targets (Mac Catalyst counts in iOS versions)
slice_minos() {
    case $1 in
        macos-*) echo 12.0 ;;
        *) echo 15.0 ;;
    esac
}

slice_archs() {
    case $1 in
        ios-arm64) echo arm64 ;;
        *) echo "arm64 x86_64" ;;
    esac
}

check_slices() {
    local xcframework=$1 identifiers
    identifiers=$(plutil -extract AvailableLibraries json -o - "$xcframework/Info.plist" |
        jq -r '.[].LibraryIdentifier' | sort | xargs)
    if [ "$identifiers" != "$slices" ]; then
        fail "$(basename "$xcframework") has slices '$identifiers', expected '$slices'"
    fi
}

check_binary() {
    local binary=$1 slice=$2 archs platforms newest
    archs=$(lipo -archs "$binary" | tr ' ' '\n' | sort | xargs)
    if [ "$archs" != "$(slice_archs "$slice")" ]; then
        fail "$binary has architectures '$archs', expected '$(slice_archs "$slice")'"
    fi
    for arch in $archs; do
        # Every member of an archive carries its own build version
        platforms=$(otool -arch "$arch" -l "$binary" |
            awk '$1 == "cmd" { cmd = $2 } cmd == "LC_BUILD_VERSION" && $1 == "platform" { print $2 }' |
            sort -u | xargs)
        if [ "$platforms" != "$(slice_platform "$slice")" ]; then
            fail "$binary ($arch) is built for platform '$platforms', expected '$(slice_platform "$slice")'"
        fi
        newest=$(otool -arch "$arch" -l "$binary" |
            awk '$1 == "cmd" { cmd = $2 } cmd == "LC_BUILD_VERSION" && $1 == "minos" { print $2 }' |
            sort -t . -k 1,1n -k 2,2n | tail -n 1)
        if [ "$(printf '%s\n%s\n' "$newest" "$(slice_minos "$slice")" |
            sort -t . -k 1,1n -k 2,2n | tail -n 1)" != "$(slice_minos "$slice")" ]; then
            fail "$binary ($arch) has objects built for $newest, newer than $(slice_minos "$slice")"
        fi
    done
}

check_modulemap() {
    local slice=$1 search_flag=$2 search_path=$3 arch target sdk
    arch=$(slice_archs "$slice" | cut -d ' ' -f 1)
    case $slice in
        ios-arm64) target=$arch-apple-ios15.0 sdk=iphoneos ;;
        *-simulator) target=$arch-apple-ios15.0-simulator sdk=iphonesimulator ;;
        *-maccatalyst) target=$arch-apple-ios15.0-macabi sdk=macosx ;;
        macos-*) target=$arch-apple-macos12.0 sdk=macosx ;;
    esac
    # With modules enabled the include resolves through the module map
    if ! echo '#include <yaxi/routex-client.h>' |
        xcrun --sdk "$sdk" clang++ -target "$target" -std=c++17 -fmodules -fcxx-modules \
            -fmodules-cache-path="$module_cache" "$search_flag" "$search_path" \
            -fsyntax-only -x c++ -; then
        fail "the yaxi module does not build for $slice ($search_flag)"
    fi
}

static="$build/RoutexClientCxxStatic.xcframework"
check_slices "$static"
for slice in $slices; do
    archive="$static/$slice/libroutex_client_cxx.a"
    check_binary "$archive" "$slice"
    for arch in $(slice_archs "$slice"); do
        if ! otool -arch "$arch" -l "$archive" | contains 'sectname __debug_line'; then
            fail "$archive ($arch) has no line tables"
        fi
    done
    check_modulemap "$slice" -I "$static/$slice/Headers"
done

dynamic="$build/RoutexClientCxxDynamic.xcframework"
check_slices "$dynamic"
for slice in $slices; do
    framework="$dynamic/$slice/yaxi.framework"
    binary="$framework/yaxi"
    dsym="$dynamic/$slice/dSYMs/yaxi.framework.dSYM"
    check_binary "$binary" "$slice"

    install_name=$(otool -D "$binary" | tail -n 1)
    case $slice in
        ios-*-maccatalyst | macos-*) expected=@rpath/yaxi.framework/Versions/A/yaxi ;;
        *) expected=@rpath/yaxi.framework/yaxi ;;
    esac
    if [ "$install_name" != "$expected" ]; then
        fail "$binary has install name '$install_name', expected '$expected'"
    fi

    for arch in $(slice_archs "$slice"); do
        unexpected=$(nm -arch "$arch" -gU "$binary" | awk '{ print $3 }' |
            grep -v -E '^__Z(N[KOR]*|T[ISV]N)4yaxi' || true)
        if [ -n "$unexpected" ]; then
            fail "$binary ($arch) exports symbols outside the yaxi namespace: $(echo "$unexpected" | head -n 5 | xargs)"
        fi
        if ! nm -arch "$arch" -gU "$binary" | contains ' __ZN4yaxi12RoutexClientC1E'; then
            fail "$binary ($arch) does not export the RoutexClient constructor"
        fi
        foreign=$(otool -arch "$arch" -L "$binary" | tail -n +2 | awk '{ print $1 }' |
            grep -v -E '^(@rpath/yaxi\.framework/|/usr/lib/|/System/Library/)' || true)
        if [ -n "$foreign" ]; then
            fail "$binary ($arch) links against $(echo "$foreign" | xargs)"
        fi
    done

    if [ ! -d "$dsym" ]; then
        fail "$slice has no dSYM"
        continue
    fi
    if [ "$(dwarfdump --uuid "$binary" | awk '{ print $2 }' | sort)" != \
        "$(dwarfdump --uuid "$dsym" | awk '{ print $2 }' | sort)" ]; then
        fail "the dSYM UUIDs of $slice do not match its binary"
    fi
    if ! otool -l "$dsym/Contents/Resources/DWARF/yaxi" | contains 'sectname __debug_line'; then
        fail "the dSYM of $slice has no line tables"
    fi
    check_modulemap "$slice" -F "$dynamic/$slice"
done

exit $failed
