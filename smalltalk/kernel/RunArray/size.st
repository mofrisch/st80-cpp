RunArray>>size
    | index limit count |
    index := 1.
    limit := runs size.
    count := 0.
    [ (index <= limit) ] whileTrue: [
        count := count + (runs at: index).
        index := index + 1 ].
    ^count
