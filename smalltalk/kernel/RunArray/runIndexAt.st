RunArray>>runIndexAt: index
    | run limit remaining length |
    "Subtract complete runs until the index falls inside one run."
    ((index isKindOf: SmallInteger) not) ifTrue: [ ^self error: 'RunArray index out of bounds' ].
    (index < 1) ifTrue: [ ^self error: 'RunArray index out of bounds' ].
    run := 1.
    limit := runs size.
    remaining := index.
    [ (run <= limit) ] whileTrue: [
        length := runs at: run.
        (remaining <= length) ifTrue: [ ^run ].
        remaining := remaining - length.
        run := run + 1 ].
    ^self error: 'RunArray index out of bounds'
