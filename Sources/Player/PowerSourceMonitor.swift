import Combine
import Foundation
import IOKit.ps
import PlayerPresentation

/// Uses power-source notifications, with no polling timer or charging-state heuristic.
/// A full battery or paused charging still counts as plugged in when supplied by AC.
final class PowerSourceMonitor {
    @Published private(set) var isOnACPower: Bool { didSet { onChange?() } }
    /// Called on the main thread when the power source changes.
    var onChange: (() -> Void)?
    private let readACPower: () -> Bool
    private var source: CFRunLoopSource?

    init(readACPower: @escaping () -> Bool = PowerSourceMonitor.readACPower,
         observesChanges: Bool = true) {
        self.readACPower = readACPower
        isOnACPower = readACPower()
        if observesChanges {
            source = IOPSNotificationCreateRunLoopSource({ context in
                guard let context else { return }
                Unmanaged<PowerSourceMonitor>.fromOpaque(context).takeUnretainedValue().refresh()
            }, Unmanaged.passUnretained(self).toOpaque())?.takeRetainedValue()
            if let source { CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes) }
            // Close the gap between the initial snapshot and registration.
            refresh()
        }
    }

    func refresh() {
        let connected = readACPower()
        if connected != isOnACPower { isOnACPower = connected }
    }

    static func readACPower() -> Bool {
        guard let info = IOPSCopyPowerSourcesInfo()?.takeRetainedValue(),
              let type = IOPSGetProvidingPowerSourceType(info)?.takeUnretainedValue() else { return false }
        return type as String == kIOPMACPowerKey
    }

    deinit {
        if let source {
            CFRunLoopRemoveSource(CFRunLoopGetMain(), source, .commonModes)
            CFRunLoopSourceInvalidate(source)
        }
    }
}
