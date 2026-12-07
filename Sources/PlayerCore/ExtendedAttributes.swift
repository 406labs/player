import Foundation
#if canImport(Darwin)
import Darwin
#elseif canImport(Glibc)
import Glibc
import CXattr
#endif

/// File extended attributes, hiding the Darwin and Linux signature differences.
/// Linux only lets unprivileged processes use names in the `user.` namespace.
public enum ExtendedAttributes {
    /// Returns nil when the attribute is missing or unreadable.
    public static func read(_ name: String, at path: String, maximumSize: Int = 1_048_576) -> Data? {
        let size = rawGet(path, name, nil, 0)
        guard size > 0, size < maximumSize else { return nil }
        var data = Data(count: size)
        let count = data.withUnsafeMutableBytes { rawGet(path, name, $0.baseAddress, size) }
        return count == size ? data : nil
    }

    /// Reads an attribute, distinguishing "missing" (nil) from other failures (thrown).
    public static func readIfPresent(_ name: String, at path: String) throws -> Data? {
        let size = rawGet(path, name, nil, 0)
        if size < 0 {
            if errno == missingAttributeError { return nil }
            throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO)
        }
        if size == 0 { return Data() }
        var data = Data(count: size)
        let count = data.withUnsafeMutableBytes { rawGet(path, name, $0.baseAddress, size) }
        guard count == size else { throw POSIXError(.EIO) }
        return data
    }

    /// Returns false when the filesystem refuses the attribute.
    @discardableResult
    public static func write(_ data: Data, named name: String, at path: String) -> Bool {
        data.withUnsafeBytes { rawSet(path, name, $0.baseAddress, data.count) } == 0
    }

    /// Returns false when the attribute was missing or the filesystem refused the removal.
    @discardableResult
    public static func remove(_ name: String, at path: String) -> Bool {
        #if canImport(Darwin)
        removexattr(path, name, 0) == 0
        #else
        removexattr(path, name) == 0
        #endif
    }

    public static var missingAttributeError: Int32 {
        #if canImport(Darwin)
        ENOATTR
        #else
        ENODATA
        #endif
    }

    private static func rawGet(_ path: String, _ name: String, _ value: UnsafeMutableRawPointer?, _ size: Int) -> Int {
        #if canImport(Darwin)
        getxattr(path, name, value, size, 0, 0)
        #else
        getxattr(path, name, value, size)
        #endif
    }

    private static func rawSet(_ path: String, _ name: String, _ value: UnsafeRawPointer?, _ size: Int) -> Int32 {
        #if canImport(Darwin)
        setxattr(path, name, value, size, 0, 0)
        #else
        setxattr(path, name, value, size, 0)
        #endif
    }
}
