Fraction>>/ aNumber
    | other divisor |
    other := self coerce: aNumber.
    (other numerator = 0) ifTrue: [ ^self error: 'zero denominator' ].
    divisor := numerator negativeGcd: other numerator.
    (other numerator > 0) ifTrue: [ ^self divide: other topDivisor: divisor negated ].
    ^self divide: other topDivisor: divisor
