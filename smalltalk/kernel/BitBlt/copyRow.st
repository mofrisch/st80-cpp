BitBlt>>copyRow: row startingAt: firstColumn width: columns step: step delta: delta
    | column remaining |
    column := firstColumn.
    remaining := columns.
    [remaining > 0] whileTrue: [
        self copyPixelAt: (column @ row) delta: delta.
        column := column + step.
        remaining := remaining - 1 ].
    ^self
