-- Only ASCII digits count: AppleScript's text comparisons also match other scripts' digits, such as "٥" or "５".
on isDigits(candidate, maximum)
    if candidate is "" then return false
    set codePoints to (id of candidate) as list
    if maximum > 0 and (count of codePoints) > maximum then return false
    repeat with codePoint in codePoints
        if codePoint < 48 or codePoint > 57 then return false
    end repeat
    return true
end isDigits

-- Player writes one percentage, such as "30%", on the first line.
on isPercentage(commentLine)
    if commentLine does not end with "%" or (length of commentLine) < 2 then return false
    return isDigits(text 1 thru -2 of commentLine, 3)
end isPercentage

-- Older versions also wrote a line such as "last-seen: 20% (1 / 5)", so only that exact form counts as theirs.
on isLegacyLine(commentLine)
    considering case
        if commentLine does not start with "last-seen: " or commentLine does not end with ")" then return false
    end considering
    if (length of commentLine) < 21 then return false
    set savedDelimiters to AppleScript's text item delimiters
    set AppleScript's text item delimiters to "% ("
    set halves to text items of (text 12 thru -2 of commentLine)
    set AppleScript's text item delimiters to " / "
    if (count of halves) is 2 then
        set counts to text items of (item 2 of halves)
    else
        set counts to {}
    end if
    set AppleScript's text item delimiters to savedDelimiters
    if (count of counts) is not 2 then return false
    return isDigits(item 1 of halves, 3) and isDigits(item 1 of counts, 0) and isDigits(item 2 of counts, 0)
end isLegacyLine

-- The percentage goes on the first line. Only Player's own header is replaced, so
-- everything else stays as written, blank lines and lines that look like progress included.
on updatedComment(existingComment, progressLine)
    -- Split on linefeeds only, as Player writes them, so a return inside a note stays as written.
    set commentLines to {}
    if existingComment is not "" then
        set savedDelimiters to AppleScript's text item delimiters
        set AppleScript's text item delimiters to linefeed
        set commentLines to text items of existingComment
        set AppleScript's text item delimiters to savedDelimiters
    end if
    set header to 0
    if commentLines is not {} then
        if isPercentage(item 1 of commentLines) then set header to 1
    end if
    repeat while header < (count of commentLines)
        if not isLegacyLine(item (header + 1) of commentLines) then exit repeat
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
