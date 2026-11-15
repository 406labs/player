import Foundation
import Testing
@testable import PlayerCore

struct VisualSubtitleTimingTests {
    @Test func followingShiftPreservesEarlierOverlapsAndCompounds() throws {
        let earlier = SubtitleCue(id: 0, start: 2, end: 12, text: "Earlier overlap")
        let current = SubtitleCue(id: 1, start: 8, end: 10, text: "Current")
        let later = SubtitleCue(id: 2, start: 15, end: 19, text: "Later")
        var sync = SubtitleSync(offset: 1, rate: 1.02)
        sync.shiftFollowing(from: current.start, by: 2)
        #expect(sync.videoTime(for: earlier.start) == 3.04)
        #expect(abs(sync.videoTime(for: earlier.end, cueStart: earlier.start) - 13.24) < 0.00001)
        #expect(abs(sync.videoTime(for: current.start) - 11.16) < 0.00001)
        #expect(abs(sync.videoTime(for: later.start) - 18.3) < 0.00001)
        sync.shiftFollowing(from: later.start, by: -1)
        sync.offset += 0.5
        #expect(abs(sync.videoTime(for: later.start) - 17.8) < 0.00001)
        let exported = Subtitles.parse(Subtitles.exportSRT([earlier, current, later], sync: sync))
        #expect(exported[0].end == 13.74)
        #expect(exported[1].start == 11.66)
        #expect(exported[2].start == 17.8)
        #expect(try JSONDecoder().decode(SubtitleSync.self, from: JSONEncoder().encode(sync)) == sync)
        let legacy = try JSONDecoder().decode(SubtitleSync.self, from: Data(#"{"offset":1.5,"rate":1.02}"#.utf8))
        #expect(legacy.shifts.isEmpty && legacy.offset == 1.5 && legacy.rate == 1.02)
    }
    @Test func followingShiftsCancelAndFocusUsesCorrectedOrder() {
        var sync = SubtitleSync()
        sync.shiftFollowing(from: 8, by: -7)
        let cues = [SubtitleCue(id: 0, start: 2, end: 5, text: "Earlier"),
                    SubtitleCue(id: 1, start: 8, end: 12, text: "Moved before earlier")]
        #expect(Subtitles.activeCueIDs(cues, at: 1.5, sync: sync) == [1])
        #expect(Subtitles.activeCueIDs(cues, at: 3, sync: sync) == [0])
        sync.shiftFollowing(from: 8, by: 7)
        #expect(sync == SubtitleSync())
    }
    @Test func continuousZoomKeepsTimeUnderPointer() {
        let range = VisualSubtitleTiming.zoomedRange(start: 40, span: 30, delta: 1, anchor: 0.3, duration: 200)
        #expect(range.span < 30 && range.span > 29)
        #expect(abs(range.start + range.span * 0.3 - 49) < 0.00001)
        let reversed = VisualSubtitleTiming.zoomedRange(start: range.start, span: range.span, delta: -1, anchor: 0.3, duration: 200)
        #expect(abs(reversed.start - 40) < 0.00001 && abs(reversed.span - 30) < 0.00001)
    }
    @Test func zoomClampsAtUsefulLimitsAndMediaEdges() {
        let close = VisualSubtitleTiming.zoomedRange(start: 0, span: 2, delta: 80, anchor: 0, duration: 24)
        #expect(close.start == 0 && close.span == 2)
        let wide = VisualSubtitleTiming.zoomedRange(start: 10, span: 120, delta: -80, anchor: 1, duration: 24)
        #expect(wide.start == 0 && wide.span == 120)
        let end = VisualSubtitleTiming.zoomedRange(start: 80, span: 20, delta: -10, anchor: 1, duration: 100)
        #expect(abs(end.start + end.span - 100) < 0.00001)
    }
    @Test func waveformKeepsTimingAndDetectsSoundAfterSilence() {
        var pcm = Data()
        for sample in 0..<1600 {
            let value: Int16 = (400..<800).contains(sample) ? -16384 : 0
            let bits = UInt16(bitPattern: value)
            pcm.append(UInt8(bits & 255)); pcm.append(UInt8(bits >> 8))
        }
        let waveform = AudioWaveform(pcm: pcm, start: 12.5)
        #expect(waveform.peaks.count == 20)
        #expect(waveform.peaks.max() == 0.5)
        #expect(waveform.onsets == [12.55])
        #expect(waveform.interval == 0.01)
    }
    @Test func waveformHandlesSilencePartialBinsAndTruncatedSample() {
        let waveform = AudioWaveform(pcm: Data(repeating: 0, count: 163), start: 0)
        #expect(waveform.peaks == [0, 0])
        #expect(waveform.onsets.isEmpty)
        #expect(AudioWaveform(pcm: Data(), start: 0).peaks.isEmpty)
    }
    @Test func snappingRespectsDriftAndNearestBoundary() {
        let cue = SubtitleCue(id: 1, start: 10, end: 12, text: "Hello")
        let result = VisualSubtitleTiming.snappedOffset(proposed: 1.04, cue: cue, rate: 1.1, targets: [12], tolerance: 0.1)
        #expect(abs(result.offset - 1) < 0.00001)
        #expect(result.target == 12)
        let end = VisualSubtitleTiming.snappedOffset(proposed: 1, cue: cue, rate: 1.1, targets: [14.24], tolerance: 0.1)
        #expect(abs(end.offset - 1.04) < 0.00001)
        #expect(end.target == 14.24)
    }
    @Test func snappingLeavesDistantAndBypassedTargetsAlone() {
        let cue = SubtitleCue(id: 1, start: 10, end: 12, text: "Hello")
        let distant = VisualSubtitleTiming.snappedOffset(proposed: 1, cue: cue, rate: 1, targets: [20], tolerance: 0.1)
        #expect(distant.offset == 1 && distant.target == nil)
        let bypass = VisualSubtitleTiming.snappedOffset(proposed: 1.04, cue: cue, rate: 1, targets: [11], tolerance: 0)
        #expect(bypass.offset == 1.04 && bypass.target == nil)
    }
    @Test func viewportStaysInsideMedia() {
        #expect(VisualSubtitleTiming.rangeStart(center: 1, span: 30, duration: 120) == 0)
        #expect(VisualSubtitleTiming.rangeStart(center: 119, span: 30, duration: 120) == 90)
        #expect(VisualSubtitleTiming.rangeStart(center: 10, span: 30, duration: 12) == 0)
        #expect(VisualSubtitleTiming.rangeStart(center: 60, span: 10, duration: 120) == 55)
    }
}
