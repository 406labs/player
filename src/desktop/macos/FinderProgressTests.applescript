-- Checks how FinderProgress.applescript rewrites a Finder comment, without asking Finder.
on expect(actual, expected, what)
    considering case
        if actual is not expected then error what & ": got " & quoted form of actual & ", expected " & quoted form of expected
    end considering
end expect

on joined(commentLines)
    set savedDelimiters to AppleScript's text item delimiters
    set AppleScript's text item delimiters to linefeed
    set commentText to commentLines as text
    set AppleScript's text item delimiters to savedDelimiters
    return commentText
end joined

on run argv
    set compiled to (do shell script "mktemp -t FinderProgress") & ".scpt"
    do shell script "osacompile -o " & quoted form of compiled & " " & quoted form of (item 1 of argv)
    set progress to load script (POSIX file compiled)
    do shell script "rm -f " & quoted form of compiled

    -- The percentage replaces Player's header, including an older version's last-seen line, and keeps the user's notes.
    expect(progress's updatedComment("", "12%"), "12%", "empty comment")
    set notes to joined({"40%", "last-seen: 20% (1 / 5)", "Great episode", "", "100% fun"})
    set kept to joined({"Great episode", "", "100% fun"})
    set notes to progress's updatedComment(notes, "57%")
    expect(notes, "57%" & linefeed & kept, "older progress lines")
    expect(progress's updatedComment(notes, "100%"), "100%" & linefeed & kept, "second update")
    expect(progress's updatedComment(joined({"last-seen: 7% (12 / 140)", "Notes"}), "8%"), "8%" & linefeed & "Notes", "older line without a percentage")

    -- Notes below the percentage stay as written, even lines that look like progress.
    set personal to joined({"Sound mix", "50%", "last-seen: at the cinema"})
    set current to personal
    repeat with percent in {"30%", "31%", "30%"}
        set current to progress's updatedComment(current, percent as text)
        expect(current, (percent as text) & linefeed & personal, "notes that look like progress")
    end repeat

    -- Notes that start the comment, and blank lines after the percentage, are not Player's.
    set cases to {{joined({"last-seen: at the cinema", "Sound mix"}), joined({"last-seen: at the cinema", "Sound mix"})}, ¬
        {joined({"25%", "", "50%", "last-seen: at the cinema", "Sound mix"}), joined({"", "50%", "last-seen: at the cinema", "Sound mix"})}, ¬
        {joined({"", "40%", "Notes"}), joined({"", "40%", "Notes"})}}
    repeat with caseRef in cases
        set current to item 1 of caseRef
        repeat with percent in {"30%", "31%", "30%"}
            set current to progress's updatedComment(current, percent as text)
            expect(current, (percent as text) & linefeed & (item 2 of caseRef), "notes at the start")
        end repeat
    end repeat

    -- Only Player's exact lines count as progress.
    repeat with lookalike in {"LAST-SEEN: 2% (1 / 5)", "last-seen: 3", "last-seen: 1234% (1 / 5)", "last-seen: 2% (1/5)", "last-seen: 2% ( / 5)", "last-seen: 2% (1 / 5) ", "last-seen: 2% (1 / 5)x", "1234%", "%", "5 %"}
        set kept to joined({lookalike as text, "Notes"})
        expect(progress's updatedComment(kept, "6%"), "6%" & linefeed & kept, "first lines that aren't progress")
        expect(progress's updatedComment("5%" & linefeed & kept, "6%"), "6%" & linefeed & kept, "lines that aren't progress")
    end repeat
    expect(progress's updatedComment(joined({"5%", "", ""}), "6%"), joined({"6%", "", ""}), "blank lines after the percentage")
    expect(progress's updatedComment("5%" & linefeed, "6%"), "6%" & linefeed, "trailing linefeed")
    set older to joined({"5%", "last-seen: 2% (1 / 5)", "last-seen: 3% (2 / 5)", "Notes"})
    expect(progress's updatedComment(older, "6%"), "6%" & linefeed & "Notes", "several older lines")

    -- Digits from other scripts aren't Player's, and only linefeeds separate lines.
    -- A zero-width joiner or combining mark is part of the line, not of the character before it.
    set joiner to character id 8205
    set accent to character id 769
    repeat with lookalike in {"５%", "٥%", "5" & accent & "%", "5%" & accent, "last-seen: 2% (1 / ٥)", "last-seen: ５% (1 / 5)", ¬
        "last-seen: " & joiner & "2% (1 / 5)", "last-seen: 2% (1 / 5)" & joiner, "last-seen: 2%" & accent & " (1 / 5)", "last-seen:" & accent & " 2% (1 / 5)"}
        set kept to joined({lookalike as text, "Notes"})
        expect(progress's updatedComment(kept, "6%"), "6%" & linefeed & kept, "first lines with other characters")
        expect(progress's updatedComment("5%" & linefeed & kept, "6%"), "6%" & linefeed & kept, "lines with other characters")
    end repeat
    repeat with separator in {return, return & linefeed}
        set kept to "5%" & separator & "Note"
        expect(progress's updatedComment(kept, "6%"), "6%" & linefeed & kept, "returns inside a line")
    end repeat
    return "ok"
end run
