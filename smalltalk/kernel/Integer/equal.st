Integer>>= anObject
    (anObject isKindOf: Integer) ifTrue: [ ^self equalInteger: anObject ].
    (anObject isKindOf: Fraction) ifTrue: [ ^anObject = self ].
    ^super = anObject
