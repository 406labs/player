import CGtk4

/// GObject casts. GTK's C macros (`GTK_WINDOW(x)`) don't import into Swift, and
/// every widget pointer is the same GObject underneath, so a typed rebind is safe
/// whenever the object really is of that class.
@inline(__always)
func cast<T>(_ pointer: UnsafeMutableRawPointer?) -> UnsafeMutablePointer<T> {
    pointer!.assumingMemoryBound(to: T.self)
}

@inline(__always)
func cast<T, U>(_ pointer: UnsafeMutablePointer<U>?) -> UnsafeMutablePointer<T> {
    UnsafeMutableRawPointer(pointer!).assumingMemoryBound(to: T.self)
}

@inline(__always)
func raw<U>(_ pointer: UnsafeMutablePointer<U>?) -> UnsafeMutableRawPointer? {
    pointer.map { UnsafeMutableRawPointer($0) }
}

/// Final GObject types (`AdwStatusPage`, `AdwHeaderBar`…) import as opaque pointers.
@inline(__always)
func opaque<U>(_ pointer: UnsafeMutablePointer<U>?) -> OpaquePointer? {
    pointer.map { OpaquePointer($0) }
}

@inline(__always)
func cast<U>(_ pointer: UnsafeMutablePointer<U>?) -> OpaquePointer {
    OpaquePointer(pointer!)
}

@inline(__always)
func cast<T>(_ pointer: OpaquePointer?) -> UnsafeMutablePointer<T> {
    UnsafeMutablePointer<T>(pointer!)
}

@inline(__always)
func cast(_ pointer: OpaquePointer?) -> OpaquePointer { pointer! }

@inline(__always)
func raw(_ pointer: OpaquePointer?) -> UnsafeMutableRawPointer? {
    pointer.map { UnsafeMutableRawPointer($0) }
}
