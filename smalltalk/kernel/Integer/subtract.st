Integer>>- aNumber
    (aNumber isKindOf: Integer) ifTrue: [ ^self addInteger: aNumber withSign: aNumber digitSign negated ].
    ^(self fractionFor: aNumber) - aNumber
