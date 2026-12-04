Integer>>rem: divisor
    (divisor = -1) ifTrue: [ ^0 ].
    ^super rem: divisor
