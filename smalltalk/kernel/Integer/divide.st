Integer>>/ aNumber
    (aNumber isKindOf: Integer) ifTrue: [
        ^Fraction reducedNumerator: self divisionOperand denominator: aNumber divisionOperand ].
    ^(self fractionFor: aNumber) / aNumber
