import Foundation

public struct AudioWaveform: Sendable {
    public let start: Double
    public let interval: Double
    public let peaks: [Float]
    public let onsets: [Double]

    /// FFmpeg supplies mono, little-endian signed PCM. Keep 10 ms peak bins.
    public init(pcm: Data, start: Double, sampleRate: Int = 8000) {
        self.start = start
        let samplesPerBin = max(1, sampleRate / 100)
        interval = Double(samplesPerBin) / Double(max(1, sampleRate))
        var bins: [Float] = []
        pcm.withUnsafeBytes { raw in
            let bytes = raw.bindMemory(to: UInt8.self)
            var peak: Float = 0
            for sample in 0..<(bytes.count / 2) {
                let value = Int16(bitPattern: UInt16(bytes[sample * 2]) | UInt16(bytes[sample * 2 + 1]) << 8)
                peak = max(peak, abs(Float(value)) / 32768)
                if (sample + 1) % samplesPerBin == 0 { bins.append(peak); peak = 0 }
            }
            if (bytes.count / 2) % samplesPerBin != 0 { bins.append(peak) }
        }
        peaks = bins
        let threshold = max(0.025, (bins.max() ?? 0) * 0.18)
        var starts: [Double] = []
        var quietBins = 5
        for (index, peak) in bins.enumerated() {
            if peak < threshold { quietBins += 1 }
            else {
                if quietBins >= 5 { starts.append(start + Double(index) * interval) }
                quietBins = 0
            }
        }
        onsets = starts
    }
}

public enum VisualSubtitleTiming {
    /// Exponential zoom keeps the time under the pointer fixed until a media edge.
    public static func zoomedRange(start: Double, span: Double, delta: Double, anchor: Double,
                                   duration: Double) -> (start: Double, span: Double) {
        let fraction = min(1, max(0, anchor))
        let time = start + span * fraction
        let nextSpan = min(120, max(2, span * exp(-min(80, max(-80, delta)) * 0.012)))
        let nextStart = max(0, min(max(0, duration - nextSpan), time - nextSpan * fraction))
        return (nextStart, nextSpan)
    }
    /// Snap either boundary of the grabbed cue without changing the drift rate.
    public static func snappedOffset(proposed: Double, cue: SubtitleCue, rate: Double,
                                     targets: [Double], tolerance: Double) -> (offset: Double, target: Double?) {
        var result = proposed
        var nearest: Double?
        var distance = max(0, tolerance)
        for target in targets where target.isFinite {
            for boundary in [cue.start, cue.end] {
                let candidate = target - boundary * rate
                let delta = abs(candidate - proposed)
                if delta <= distance { result = candidate; nearest = target; distance = delta }
            }
        }
        return (result, nearest)
    }

    public static func rangeStart(center: Double, span: Double, duration: Double) -> Double {
        max(0, min(max(0, duration - span), center - span / 2))
    }
}
