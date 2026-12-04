Integer>>fractionFor: aNumber
    (aNumber isKindOf: Fraction) ifTrue: [ ^self asFraction ].
    ^self error: 'unsupported integer arithmetic operands'
