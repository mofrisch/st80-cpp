Fraction>>= anObject
    (anObject isKindOf: Fraction) ifTrue: [ ^self equalFraction: anObject ].
    (anObject isKindOf: Integer) ifTrue: [ ^self equalInteger: anObject ].
    ^false
