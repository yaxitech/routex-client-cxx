// swift-tools-version: 5.9
import PackageDescription

// Set at the release tags by the "Prepare release" workflow
let version = "0.0.0"
let staticChecksum = "0000000000000000000000000000000000000000000000000000000000000000"
let dynamicChecksum = "0000000000000000000000000000000000000000000000000000000000000000"

// apple/build-xcframeworks.sh builds into apple/build/
let local = Context.environment["YAXI_LOCAL_XCFRAMEWORKS"] != nil

func xcframework(_ name: String, checksum: String) -> Target {
    if local {
        return .binaryTarget(name: name, path: "apple/build/\(name).xcframework")
    }
    return .binaryTarget(
        name: name,
        url:
            "https://github.com/yaxitech/routex-client-cxx/releases/download/v\(version)/\(name).xcframework.zip",
        checksum: checksum
    )
}

let package = Package(
    name: "routex-client-cxx",
    platforms: [.iOS(.v15), .macOS(.v12), .macCatalyst(.v15)],
    products: [
        .library(name: "RoutexClientCxx", targets: ["RoutexClientCxx"]),
        .library(name: "RoutexClientCxxDynamic", targets: ["RoutexClientCxxDynamic"]),
    ],
    targets: [
        // The static archive leaves its system libraries to the final link. A binary
        // target cannot declare them, so this one does.
        .target(
            name: "RoutexClientCxx",
            dependencies: ["RoutexClientCxxStatic"],
            path: "apple/Sources/RoutexClientCxx",
            publicHeadersPath: ".",
            linkerSettings: [
                .linkedFramework("CoreFoundation"),
                .linkedFramework("Security"),
                .linkedLibrary("c++"),
                .linkedLibrary("iconv"),
            ]
        ),
        xcframework("RoutexClientCxxStatic", checksum: staticChecksum),
        xcframework("RoutexClientCxxDynamic", checksum: dynamicChecksum),
    ]
)
