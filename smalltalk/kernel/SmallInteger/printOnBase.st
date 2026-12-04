SmallInteger>>printOn: stream base: radix
    ((radix between: 2 and: 36) not) ifTrue: [ ^self error: 'print base must be between 2 and 36' ].
    (self < 0) ifTrue: [ ^self printSignedOn: stream base: radix ].
    ^self negated printMagnitudeOn: stream base: radix
