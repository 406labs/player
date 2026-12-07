import Foundation
import Testing
#if canImport(CryptoKit)
import CryptoKit
#else
import Crypto
#endif

/// Cache and record keys are SHA-256 hex strings, so both platforms must agree on them.
struct DigestTests {
    @Test func sha256MatchesTheStandardTestVector() {
        let hex = SHA256.hash(data: Data("abc".utf8)).map { String(format: "%02x", $0) }.joined()
        #expect(hex == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
    }
}
