// swift-tools-version: 6.0
import PackageDescription

// The manifest is compiled for the host, so each platform only sees its own UI targets.
// Shared targets are declared once, below.
var targets: [Target] = [
    .systemLibrary(name: "CMpv", pkgConfig: "mpv", providers: [.brew(["mpv"]), .apt(["libmpv-dev"])]),
    .target(name: "CXattr"),
    .target(name: "PlayerCore", dependencies: [
        // macOS uses CryptoKit; swift-crypto stands in for it elsewhere.
        .product(name: "Crypto", package: "swift-crypto", condition: .when(platforms: [.linux])),
        .target(name: "CXattr", condition: .when(platforms: [.linux]))
    ]),
    .testTarget(name: "PlayerCoreTests", dependencies: [
        "PlayerCore", .product(name: "Crypto", package: "swift-crypto", condition: .when(platforms: [.linux]))
    ]),
    .target(name: "PlayerEngine", dependencies: ["PlayerCore", "CMpv"]),
    .target(name: "PlayerPresentation", dependencies: ["PlayerCore", "PlayerEngine"]),
    .testTarget(name: "PlayerPresentationTests", dependencies: ["PlayerPresentation", "PlayerEngine", "PlayerCore"])
]
var products: [Product] = []

#if os(macOS)
targets += [
    .target(name: "MPVBridge", dependencies: ["CMpv"], linkerSettings: [.linkedFramework("OpenGL")]),
    .executableTarget(name: "Player", dependencies: ["PlayerCore", "PlayerEngine", "PlayerPresentation", "CMpv", "MPVBridge"],
                      resources: [.copy("Resources/FinderProgress.applescript")]),
    .testTarget(name: "PlayerUpdateTests", dependencies: ["Player"])
]
products.append(.executable(name: "Player", targets: ["Player"]))
#else
targets += [
    .systemLibrary(name: "CEpoxy", pkgConfig: "epoxy", providers: [.apt(["libepoxy-dev"])]),
    // GTK hands mpv its GL context; epoxy resolves GL functions on both EGL and GLX.
    .target(name: "MPVBridge", dependencies: ["CMpv", "CEpoxy"]),
    .systemLibrary(name: "CGtk4", pkgConfig: "gtk4", providers: [.apt(["libgtk-4-dev"])]),
    .systemLibrary(name: "CAdwaita", pkgConfig: "libadwaita-1", providers: [.apt(["libadwaita-1-dev"])]),
    .executableTarget(name: "PlayerGTK", dependencies: ["PlayerCore", "PlayerEngine", "PlayerPresentation",
                                                         "CMpv", "MPVBridge", "CEpoxy", "CGtk4", "CAdwaita"]),
    .testTarget(name: "PlayerGTKTests", dependencies: ["PlayerGTK", "PlayerCore", "PlayerEngine", "PlayerPresentation", "CGtk4", "CAdwaita"])
]
products.append(.executable(name: "Player", targets: ["PlayerGTK"]))
#endif

let package = Package(
    name: "Player",
    platforms: [.macOS(.v14)],
    products: products,
    dependencies: [.package(url: "https://github.com/apple/swift-crypto.git", "3.0.0" ..< "6.0.0")],
    targets: targets,
    swiftLanguageModes: [.v5]
)
