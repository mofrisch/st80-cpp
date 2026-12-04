Integer>>< aNumber
    (aNumber isKindOf: Integer) ifTrue: [ ^self lessThanInteger: aNumber ].
    (aNumber isKindOf: Fraction) ifTrue: [ ^self lessThanFraction: aNumber ].
    ^(self fractionFor: aNumber) < aNumber
