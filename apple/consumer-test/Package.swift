// swift-tools-version: 5.9
import PackageDescription

// Links the static product unless YAXI_LINKAGE=dynamic. Needs YAXI_LOCAL_XCFRAMEWORKS
// set for the root package.
let product =
    Context.environment["YAXI_LINKAGE"] == "dynamic" ? "RoutexClientCxxDynamic" : "RoutexClientCxx"

let package = Package(
    name: "consumer-test",
    platforms: [.iOS(.v15), .macOS(.v12), .macCatalyst(.v15)],
    products: [
        // Dynamic, so that building it for any platform links the library in
        .library(name: "Smoke", type: .dynamic, targets: ["Smoke"])
    ],
    dependencies: [.package(name: "routex-client-cxx", path: "../..")],
    targets: [
        .target(
            name: "Smoke",
            dependencies: [.product(name: product, package: "routex-client-cxx")]
        ),
        // Not "smoke": that collides with Smoke on case-insensitive file systems
        .executableTarget(name: "consumer", dependencies: ["Smoke"]),
    ],
    cxxLanguageStandard: .cxx17
)
