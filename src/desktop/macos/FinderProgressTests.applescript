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

    -- The percentage replaces older progress lines and keeps the user's notes.
    expect(progress's updatedComment("", "12%"), "12%", "empty comment")
    set notes to joined({"", "40%", "last-seen: 3", "Great episode", "", "100% fun"})
    set kept to joined({"Great episode", "", "100% fun"})
    set notes to progress's updatedComment(notes, "57%")
    expect(notes, "57%" & linefeed & kept, "older progress lines")
    expect(progress's updatedComment(notes, "100%"), "100%" & linefeed & kept, "second update")

    -- Notes below the percentage stay as written, even lines that look like progress.
    set personal to joined({"Sound mix", "50%", "last-seen: at the cinema"})
    set current to personal
    repeat with percent in {"30%", "31%", "30%"}
        set current to progress's updatedComment(current, percent as text)
        expect(current, (percent as text) & linefeed & personal, "notes that look like progress")
    end repeat

    -- Only Player's exact lines count as progress.
    set lookalikes to joined({"LAST-SEEN: 2", "1234%", "%", "Notes"})
    expect(progress's updatedComment(lookalikes, "5%"), "5%" & linefeed & lookalikes, "lines that aren't progress")
    expect(progress's updatedComment(joined({"5%", "", ""}), "6%"), "6%", "only progress lines")
    return "ok"
end run
