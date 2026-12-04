Set>>do: aBlock
    | index |
    index := 1.
    [ index <= tally ] whileTrue: [
        aBlock value: (self basicAt: index).
        index := index + 1 ].
    ^self
