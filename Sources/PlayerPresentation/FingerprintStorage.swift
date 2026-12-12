import Foundation
import Observation
import PlayerCore

/// Measures, trims and clears the intro and outro fingerprint store off the main thread,
/// and publishes how much it uses on the main scheduler. Dismissed segments are never removed.
@Observable
public final class FingerprintStorage {
    public private(set) var usageBytes = 0
    /// True while maintenance runs, so a view can disable its buttons.
    public private(set) var updating = false

    @ObservationIgnored private let directory: URL
    @ObservationIgnored private let scheduler: MainScheduler
    @ObservationIgnored private let queue: DispatchQueue
    public static let maintenanceQueue = DispatchQueue(label: "player.fingerprint-cache-maintenance", qos: .utility)

    public init(directory: URL, scheduler: MainScheduler, queue: DispatchQueue = FingerprintStorage.maintenanceQueue) {
        self.directory = directory; self.scheduler = scheduler; self.queue = queue
    }

    public func refresh() { run { _ in } }

    /// Removes the least recently used fingerprints until the store fits in `bytes`.
    public func trim(toBytes bytes: Int) {
        run { IntroCacheStorage(directory: $0, maximumBytes: bytes).enforceLimit() }
    }

    /// Removes cached fingerprints and results.
    public func clear() {
        run { IntroCacheStorage(directory: $0).clear() }
    }

    private func run(_ work: @escaping (URL) -> Void) {
        updating = true
        let directory = directory, scheduler = scheduler
        queue.async { [weak self] in
            work(directory)
            let bytes = IntroCacheStorage(directory: directory).usageBytes
            scheduler.perform {
                self?.usageBytes = bytes
                self?.updating = false
            }
        }
    }
}
