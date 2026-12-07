// swift-tools-version:5.8
import PackageDescription
import Foundation
let mode = ProcessInfo.processInfo.environment["SCENARIO_MODE"] ?? "baseline"
let package = Package(name: "SettingsTask", defaultLocalization: "en", platforms: [.macOS(.v10_13)], products: [.library(name: "Settings", targets: ["Settings"])], targets: [
.target(name: "Settings", path: "Sources/Settings", resources: [.process("Resources")]),
.executableTarget(name: "Scenario", dependencies: ["Settings"], path: mode == "target" ? "Tests/AdaptiveSizing" : (mode == "demo" ? "support/demo" : "support/baseline"))
])
