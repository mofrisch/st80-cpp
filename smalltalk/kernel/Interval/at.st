Interval>>at: index
    (index < 1) ifTrue: [ ^self error: 'Interval index out of bounds' ].
    (index > self size) ifTrue: [ ^self error: 'Interval index out of bounds' ].
    ^index - 1 * step + start
