RunArray>>setRuns: newRuns setValues: newValues
    | index limit length |
    ((newRuns isKindOf: Array) not) ifTrue: [ ^self error: 'Run lengths must be an Array' ].
    ((newValues isKindOf: Array) not) ifTrue: [ ^self error: 'Run values must be an Array' ].
    limit := newRuns size.
    (limit ~= newValues size) ifTrue: [ ^self error: 'Run lengths and values must have the same size' ].
    index := 1.
    [ (index <= limit) ] whileTrue: [
        length := newRuns at: index.
        ((length isKindOf: SmallInteger) not) ifTrue: [ ^self error: 'Run lengths must be positive integers' ].
        (length <= 0) ifTrue: [ ^self error: 'Run lengths must be positive integers' ].
        index := index + 1 ].
    runs := newRuns.
    values := newValues.
    ^self
