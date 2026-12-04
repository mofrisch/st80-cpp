Integer>>* aNumber
    (aNumber isKindOf: Integer) ifTrue: [ ^self multiplyInteger: aNumber ].
    ^(self fractionFor: aNumber) * aNumber
