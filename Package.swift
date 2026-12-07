// swift-tools-version: 6.0
import PackageDescription

// The manifest is compiled for the host, so each platform only sees its own UI targets.
// Shared targets are declared once, below.
var targets: [Target] = [
    .systemLibrary(name: "CMpv", pkgConfig: "mpv", providers: [.brew(["mpv"]), .apt(["libmpv-dev"])]),
    .target(name: "CXattr"),
    .target(name: "PlayerCore", dependencies: [
        .product(name: "Crypto", package: "swift-crypto"),
        .target(name: "CXattr", condition: .when(platforms: [.linux]))
    ]),
    .testTarget(name: "PlayerCoreTests", dependencies: ["PlayerCore", .product(name: "Crypto", package: "swift-crypto")]),
    .target(name: "PlayerPresentation", dependencies: ["PlayerCore"]),
    .testTarget(name: "PlayerPresentationTests", dependencies: ["PlayerPresentation", "PlayerCore"])
]
var products: [Product] = []

#if os(macOS)
targets += [
    .target(name: "MPVBridge", dependencies: ["CMpv"], linkerSettings: [.linkedFramework("OpenGL")]),
    .executableTarget(name: "Player", dependencies: ["PlayerCore", "CMpv", "MPVBridge"],
                      resources: [.copy("Resources/FinderProgress.applescript")])
]
products.append(.executable(name: "Player", targets: ["Player"]))
#endif

let package = Package(
    name: "Player",
    platforms: [.macOS(.v14)],
    products: products,
    dependencies: [.package(url: "https://github.com/apple/swift-crypto.git", "3.0.0" ..< "6.0.0")],
    targets: targets,
    swiftLanguageModes: [.v5]
)
