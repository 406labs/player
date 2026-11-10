on isProgressLine(commentLine)
    if commentLine starts with "last-seen: " then return true
    if commentLine does not end with "%" or (length of commentLine) < 2 then return false
    set digits to text 1 thru -2 of commentLine
    if (length of digits) > 3 then return false
    repeat with digitRef in characters of digits
        if "0123456789" does not contain (digitRef as text) then return false
    end repeat
    return true
end isProgressLine

on run argv
    set targetFile to (POSIX file (item 1 of argv)) as alias
    set progressLine to item 2 of argv
    tell application "Finder" to set existingComment to comment of targetFile
    set keptLines to {}
    repeat with commentRef in paragraphs of existingComment
        set commentLine to commentRef as text
        if not isProgressLine(commentLine) then
            if keptLines is not {} or commentLine is not "" then set end of keptLines to commentLine
        end if
    end repeat
    set savedDelimiters to AppleScript's text item delimiters
    set AppleScript's text item delimiters to linefeed
    set newComment to ({progressLine} & keptLines) as text
    set AppleScript's text item delimiters to savedDelimiters
    tell application "Finder" to set comment of targetFile to newComment
end run
