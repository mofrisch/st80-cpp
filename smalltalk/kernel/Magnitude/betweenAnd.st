Magnitude>>between: lower and: upper
    (self < lower) ifTrue: [ ^false ].
    ^self <= upper
