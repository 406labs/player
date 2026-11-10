// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "Player",
    platforms: [.macOS(.v14)],
    products: [.executable(name: "Player", targets: ["Player"])],
    targets: [
        .systemLibrary(name: "CMpv", pkgConfig: "mpv", providers: [.brew(["mpv"])]),
        .target(name: "MPVBridge", dependencies: ["CMpv"], linkerSettings: [.linkedFramework("OpenGL")]),
        .target(name: "PlayerCore"),
        .executableTarget(name: "Player", dependencies: ["PlayerCore", "CMpv", "MPVBridge"],
                          resources: [.copy("Resources/FinderProgress.applescript")]),
        .testTarget(name: "PlayerCoreTests", dependencies: ["PlayerCore"])
    ],
    swiftLanguageModes: [.v5]
)
