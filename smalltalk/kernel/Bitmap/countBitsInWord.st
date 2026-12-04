Bitmap>>countBitsInWord: word
    | remaining count |
    remaining := word.
    count := 0.
    [ (remaining > 0) ] whileTrue: [
        count := count + (remaining bitAnd: 1).
        remaining := remaining bitShift: -1 ].
    ^count
