Integer>>quo: divisor
    (divisor isKindOf: Integer) ifTrue: [ ^self quotientWithInteger: divisor ].
    ^super quo: divisor
