# Swift package

The C++ client as a Swift package of XCFrameworks, for iOS, the iOS simulator, Mac
Catalyst and macOS apps. The package lives at the root of this repository:

```swift
// Package.swift
dependencies: [
    .package(url: "https://github.com/yaxitech/routex-client-cxx", from: "<version>")
],
targets: [
    .target(
        name: "App",
        dependencies: [.product(name: "RoutexClientCxx", package: "routex-client-cxx")]
    )
]
```

In an Xcode project, add the package under *Package Dependencies* and link the
product to the target.

```cpp
#include <yaxi/routex-client.h>
```

Two products sit over the same header. Link one or the other.

| Product | XCFramework | Debug symbols |
| --- | --- | --- |
| `RoutexClientCxx` | static library | in the archive |
| `RoutexClientCxxDynamic` | `yaxi.framework` | dSYM per slice |

The static library carries line tables, so its frames symbolicate through the app's
own dSYM, which Xcode builds from them. It needs `CoreFoundation`, `Security`, `libc++`
and `libiconv` in the final link, which the product adds. The dynamic framework has to be
embedded in the app. Its dSYMs are in the XCFramework's `dSYMs` directories, for
crash reporters that ask for them.

Slices are `ios-arm64`, `ios-arm64_x86_64-simulator`, `ios-arm64_x86_64-maccatalyst`
and `macos-arm64_x86_64`, built for iOS and Mac Catalyst 15 and macOS 12.

The header is C++, so the module `yaxi` is only importable from Swift with C++
interoperability enabled. C++ and Objective-C++ sources just include it.


## Building

The Rust static libraries are cross-compiled per target outside the script and
passed in as `YAXI_LIB_DIR`, which holds `<rust target>/libroutex_client_cxx.a` for

    aarch64-apple-ios aarch64-apple-ios-sim x86_64-apple-ios
    aarch64-apple-ios-macabi x86_64-apple-ios-macabi aarch64-apple-darwin x86_64-apple-darwin

built with `IPHONEOS_DEPLOYMENT_TARGET=15.0`, `MACOSX_DEPLOYMENT_TARGET=12.0` and
`CARGO_PROFILE_RELEASE_DEBUG=line-tables-only`. `build-xcframeworks.sh` then builds
both XCFrameworks, zipped, into `apple/build/` (or the directory it is given), with
their checksums in `checksums.txt`. It needs macOS with Xcode. The dynamic library
is linked against the system libraries `Package.swift` declares for the static
product, so a missing one fails the build.

`verify-xcframeworks.sh` checks the slices, architectures and platforms, the debug
info and dSYMs, the dynamic library's exports (`exported-symbols.txt`) and
dependencies, and the module maps.

With `YAXI_LOCAL_XCFRAMEWORKS` set, `Package.swift` points at `apple/build/` instead
of the release. `consumer-test` uses that to build a consumer against either product
(`YAXI_LINKAGE=static` or `dynamic`).


## Releasing

SwiftPM reads the XCFrameworks' checksums from `Package.swift` at the release tag. Run
the *Prepare release* workflow on `main`: it builds the XCFrameworks for the version
in `Cargo.toml`, commits their checksums to `Package.swift` on the branch
`release/v<version>` on top of `main`, and drafts the release `v<version>` of that
commit with the XCFrameworks attached. `main` keeps the placeholders. Publishing the
draft creates the tag and publishes the NuGet and Android packages. That run also
checks that the release assets still match `Package.swift` and deletes the branch.
