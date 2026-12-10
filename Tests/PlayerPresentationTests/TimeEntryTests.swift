import Foundation
import Testing
import PlayerCore
@testable import PlayerPresentation

@Suite(.serialized)
struct TimeEntryTests {
    @Test func eachModeStartsFromItsOwnTimeAndLabel() {
        let jump = TimeEntry(mode: .jump, position: 750.4)
        #expect(jump.time == "" && jump.label == "")
        #expect(!jump.showsLabel)
        #expect(jump.title == "Jump to time" && jump.actionTitle == "Jump")

        let bookmark = TimeEntry(mode: .bookmark, position: 750.4)
        #expect(bookmark.time == "12:30.4" && bookmark.label == "")
        #expect(bookmark.showsLabel)
        #expect(bookmark.title == "Bookmark a time" && bookmark.actionTitle == "Bookmark")
        #expect(TimeEntry(mode: .bookmark, position: 0).time == "")

        let edit = TimeEntry(mode: .edit(Bookmark(time: 3723, label: "Twist")), position: 10)
        #expect(edit.time == "1:02:03" && edit.label == "Twist")
        #expect(edit.title == "Edit bookmark" && edit.actionTitle == "Save")
    }

    @Test func everyTimeFormatReadsAsTheSameSeconds() {
        for text in ["1:02:03", "62:03", "3723"] {
            var entry = TimeEntry(mode: .jump, position: 0)
            entry.time = text
            #expect(entry.seconds(within: 4_000) == 3723, "\(text)")
            #expect(entry.error(duration: 4_000) == nil)
        }
    }

    @Test func unreadableAndTooLateTimesAreRejected() {
        var entry = TimeEntry(mode: .jump, position: 0)
        for text in ["abc", "23:21"] {
            entry.time = text
            #expect(entry.seconds(within: 1_400) == nil)
            #expect(entry.error(duration: 1_400) == "Enter a valid time between 0:00 and 23:20.")
        }
    }

    @Test func jumpingSeeksAndRejectionLeavesTheModelAlone() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"), duration: 4_000)
        var entry = TimeEntry(model: harness.model, bookmarking: false)
        entry.time = "abc"
        let seeks = harness.engine.commands.filter { $0.first == "seek" }.count
        #expect(entry.apply(to: harness.model) == "Enter a valid time between 0:00 and 1:06:40.")
        #expect(harness.engine.commands.filter { $0.first == "seek" }.count == seeks)
        entry.time = "1:02:03"
        #expect(entry.apply(to: harness.model) == nil)
        #expect(harness.engine.commands.last { $0.first == "seek" }?[1] == "3723.0")
    }

    @Test func bookmarkingWithALabelAddsALabelledBookmark() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        harness.model.position = 750.4
        var entry = TimeEntry(model: harness.model, bookmarking: true)
        #expect(entry.mode == .bookmark && entry.time == "12:30.4")
        entry.time = "10:00"
        entry.label = "Cliffhanger"
        #expect(entry.apply(to: harness.model) == nil)
        #expect(harness.model.bookmarkList.items == [Bookmark(time: 600, label: "Cliffhanger")])
    }

    @Test func editingOnlyTheLabelKeepsTheExactBookmarkTime() throws {
        let harness = try Harness()
        harness.play(try harness.media("Episode 1.mkv"))
        harness.model.addBookmark(at: 750.45, label: "Old")
        harness.model.beginEditingBookmark(at: 750.45)
        var entry = TimeEntry(model: harness.model, bookmarking: true)
        #expect(entry.mode == .edit(Bookmark(time: 750.45, label: "Old")))
        #expect(entry.time == "12:30.4" && entry.label == "Old")
        entry.label = "New"
        #expect(entry.apply(to: harness.model) == nil)
        #expect(harness.model.bookmarkList.items == [Bookmark(time: 750.45, label: "New")])
    }
}
