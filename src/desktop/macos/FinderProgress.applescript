-- Lines are checked code point by code point. AppleScript's text comparisons match other scripts' digits,
-- such as "٥" or "５", and its characters join marks like a zero-width joiner to the character before them.
on codePoints(commentLine)
    if commentLine is "" then return {}
    return (id of commentLine) as list
end codePoints

-- Returns the position after the ASCII digits that start at startAt.
on digitsEnd(points, startAt)
    set position to startAt
    repeat while position <= (count of points)
        set codePoint to item position of points
        if codePoint < 48 or codePoint > 57 then exit repeat
        set position to position + 1
    end repeat
    return position
end digitsEnd

-- Returns whether the code points from startAt are those of expected.
on hasAt(points, startAt, expected)
    set expectedPoints to codePoints(expected)
    set endAt to startAt + (count of expectedPoints) - 1
    if startAt < 1 or endAt > (count of points) then return false
    return (items startAt thru endAt of points) = expectedPoints
end hasAt

-- Player writes one percentage, such as "30%", on the first line.
on isPercentage(commentLine)
    set points to codePoints(commentLine)
    set percentAt to digitsEnd(points, 1)
    return percentAt > 1 and percentAt < 5 and percentAt = (count of points) and hasAt(points, percentAt, "%")
end isPercentage

-- Older versions also wrote a line such as "last-seen: 20% (1 / 5)", so only that exact form counts as theirs.
on isLegacyLine(commentLine)
    set points to codePoints(commentLine)
    if not hasAt(points, 1, "last-seen: ") then return false
    set percentAt to digitsEnd(points, 12)
    if percentAt = 12 or percentAt > 15 or not hasAt(points, percentAt, "% (") then return false
    set slashAt to digitsEnd(points, percentAt + 3)
    if slashAt = percentAt + 3 or not hasAt(points, slashAt, " / ") then return false
    set closeAt to digitsEnd(points, slashAt + 3)
    return closeAt > slashAt + 3 and closeAt = (count of points) and hasAt(points, closeAt, ")")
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
