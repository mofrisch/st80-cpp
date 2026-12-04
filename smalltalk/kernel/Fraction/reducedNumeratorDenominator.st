Fraction class>>reducedNumerator: top denominator: bottom
    | divisor |
    (bottom = 0) ifTrue: [ ^self error: 'zero denominator' ].
    divisor := top negativeGcd: bottom.
    (bottom > 0) ifTrue: [ ^self reduceNumerator: top denominator: bottom by: divisor negated ].
    ^self reduceNumerator: top denominator: bottom by: divisor
