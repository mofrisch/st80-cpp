BitBlt>>copyRegion: target delta: delta xStep: xStep yStep: yStep
    "An overlap must visit the destination from the edge furthest from the source."
    | row firstColumn remaining columns |
    row := self firstCoordinateFrom: target top until: target bottom step: yStep.
    firstColumn := self firstCoordinateFrom: target left until: target right step: xStep.
    remaining := target height.
    columns := target width.
    [remaining > 0] whileTrue: [
        self copyRow: row startingAt: firstColumn width: columns step: xStep delta: delta.
        row := row + yStep.
        remaining := remaining - 1 ].
    ^self
