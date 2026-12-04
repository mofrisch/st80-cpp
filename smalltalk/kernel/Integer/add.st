Integer>>+ aNumber
    (aNumber isKindOf: Integer) ifTrue: [ ^self addInteger: aNumber withSign: aNumber digitSign ].
    ^(self fractionFor: aNumber) + aNumber
