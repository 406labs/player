import Foundation
import Observation
import PlayerCore

/// Keeps views and OS services in step with `@Observable` state outside SwiftUI. Each binding re-reads its value
/// on the main loop after a change and registers again, applying at most once per change burst.
/// Bindings live as long as the values they read; the bridge itself holds nothing.
package struct ObservationBridge {
    package let scheduler: MainScheduler
    package init(scheduler: MainScheduler) { self.scheduler = scheduler }

    package func bind<Value>(_ read: @escaping () -> Value, apply: @escaping (Value) -> Void) {
        let scheduler = self.scheduler
        let value = withObservationTracking(read) {
            // onChange runs before the mutation commits; read the new value after the hop.
            scheduler.perform { ObservationBridge(scheduler: scheduler).bind(read, apply: apply) }
        }
        apply(value)
    }
}
