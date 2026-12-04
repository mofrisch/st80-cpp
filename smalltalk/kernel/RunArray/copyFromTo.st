RunArray>>copyFrom: first to: last
    | source lastRun count copiedRuns copiedValues destination remaining offset length |
    "Trim the leading and trailing runs while keeping the result compressed."
    (last < first) ifTrue: [ ^self class new ].
    source := self runIndexAt: first.
    lastRun := self runIndexAt: last.
    count := lastRun - source + 1.
    copiedRuns := Array new: count.
    copiedValues := Array new: count.
    destination := 1.
    remaining := last - first + 1.
    offset := self runOffsetAt: first run: source.
    [ (source <= lastRun) ] whileTrue: [
        length := ((runs at: source) - offset) min: remaining.
        copiedRuns at: destination put: length.
        copiedValues at: destination put: (values at: source).
        source := source + 1.
        destination := destination + 1.
        remaining := remaining - length.
        offset := 0 ].
    ^self class runs: copiedRuns values: copiedValues
