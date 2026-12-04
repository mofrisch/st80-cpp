Integer>>printOn: stream base: radix
    ((radix between: 2 and: 36) not) ifTrue: [ ^self error: 'print base must be between 2 and 36' ].
    (self digitSign < 0) ifTrue: [ ^self printSignedDigitsOn: stream base: radix ].
    ^self printDigitsOn: stream base: radix
