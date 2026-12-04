Process>>priority: anInteger
    ((anInteger isKindOf: SmallInteger) not) ifTrue: [ ^self error: 'Process priority must be a positive integer' ].
    (anInteger <= 0) ifTrue: [ ^self error: 'Process priority must be a positive integer' ].
    priority := anInteger.
    ^self
