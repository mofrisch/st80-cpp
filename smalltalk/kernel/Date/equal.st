Date>>= anotherDate
    ((anotherDate isKindOf: Date) not) ifTrue: [ ^false ].
    (year ~= anotherDate year) ifTrue: [ ^false ].
    ^day = anotherDate day
