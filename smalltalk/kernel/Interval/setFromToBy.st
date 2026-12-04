Interval>>setFrom: first to: last by: increment
    (increment = 0) ifTrue: [ ^self error: 'Interval step must be nonzero' ].
    start := first.
    stop := last.
    step := increment.
    ^self
