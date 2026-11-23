import Testing
@testable import PlayerCore

struct TranscriptCueIndexTests {
    private func cue(_ id: Int, _ start: Double) -> SubtitleCue {
        SubtitleCue(id: id, start: start, end: start + 0.5, text: "Line \(id)")
    }

    @Test func retainsFocusThroughGapsAndSupportsBackwardSeeks() {
        let index = TranscriptCueIndex(cues: [cue(1, 2), cue(2, 8), cue(3, 15)])
        for (time, expected) in [(0.0, nil), (2, 1), (7, 1), (8, 2), (100, 3), (3, 1)] as [(Double, Int?)] {
            #expect(index.focus(at: time).currentID == expected)
        }
        #expect(index.focus(at: .nan).ids.isEmpty)
        #expect(index.focus(at: .infinity).ids.isEmpty)
        #expect(TranscriptCueIndex().focus(at: 5).ids.isEmpty)
    }

    @Test func groupsSimultaneousLinesAndKeepsOriginalTieOrder() {
        let index = TranscriptCueIndex(cues: [cue(9, 2), cue(3, 2), cue(4, 8)])
        #expect(index.focus(at: 3).ids == [9, 3])
        #expect(index.focus(at: 3).currentID == 9)
    }

    @Test func shiftedReorderedAndCoincidentCuesMatchExistingSemantics() {
        let cues = [cue(0, 10), cue(1, 0), cue(2, 20), cue(3, 10), cue(4, 30)]
        var sync = SubtitleSync(offset: 1, rate: 1.5)
        sync.shiftFollowing(from: 20, by: -30)
        let index = TranscriptCueIndex(cues: cues, sync: sync)
        for time in stride(from: -5.0, through: 50, by: 0.25) {
            let ids = Subtitles.activeCueIDs(cues, at: time, sync: sync)
            let current = cues.filter { ids.contains($0.id) }.max { $0.start < $1.start }?.id
            #expect(index.focus(at: time).ids == ids)
            #expect(index.focus(at: time).currentID == current)
        }
        #expect(TranscriptCueIndex(cues: cues, sync: SubtitleSync(rate: 0)).focus(at: 10).ids.isEmpty)
    }

    @Test func longUnsortedTranscriptMatchesReferenceAcrossTimingEdits() {
        let cues = (0..<2_000).reversed().map { cue($0, Double($0 / 2)) }
        for rate in [0.7, 1.0, 1.3] {
            var sync = SubtitleSync(offset: -1.25, rate: rate)
            sync.shiftFollowing(from: 400, by: -50)
            sync.shiftFollowing(from: 800, by: 70)
            let index = TranscriptCueIndex(cues: cues, sync: sync)
            for time in stride(from: -2.0, through: 1_400, by: 17.25) {
                let ids = Subtitles.activeCueIDs(cues, at: time, sync: sync)
                #expect(index.focus(at: time).ids == ids)
                #expect(index.focus(at: time).currentID == cues.filter { ids.contains($0.id) }.max { $0.start < $1.start }?.id)
            }
        }
    }
}
