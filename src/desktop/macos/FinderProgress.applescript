on isProgressLine(commentLine)
    considering case
        if commentLine starts with "last-seen: " then return true
    end considering
    if commentLine does not end with "%" or (length of commentLine) < 2 then return false
    set digits to text 1 thru -2 of commentLine
    if (length of digits) > 3 then return false
    repeat with digitRef in characters of digits
        if "0123456789" does not contain (digitRef as text) then return false
    end repeat
    return true
end isProgressLine

-- The percentage goes on the first line. Only Player's own lines at the top are replaced,
-- so the user's notes below stay as written, even lines that look like progress.
on updatedComment(existingComment, progressLine)
    set commentLines to paragraphs of existingComment
    set header to 0
    repeat with commentRef in commentLines
        set commentLine to commentRef as text
        if commentLine is not "" and not isProgressLine(commentLine) then exit repeat
        set header to header + 1
    end repeat
    if header < (count of commentLines) then
        set keptLines to items (header + 1) thru -1 of commentLines
    else
        set keptLines to {}
    end if
    set savedDelimiters to AppleScript's text item delimiters
    set AppleScript's text item delimiters to linefeed
    set newComment to ({progressLine} & keptLines) as text
    set AppleScript's text item delimiters to savedDelimiters
    return newComment
end updatedComment

on run argv
    set targetFile to (POSIX file (item 1 of argv)) as alias
    tell application "Finder" to set existingComment to comment of targetFile
    set newComment to updatedComment(existingComment, item 2 of argv)
    tell application "Finder" to set comment of targetFile to newComment
end run
