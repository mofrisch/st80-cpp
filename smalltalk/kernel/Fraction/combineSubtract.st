Fraction>>combine: aNumber subtract: subtract
    | other common leftScale rightScale leftTop rightTop bottom |
    other := self coerce: aNumber.
    common := denominator gcd: other denominator.
    leftScale := other denominator quo: common.
    rightScale := denominator quo: common.
    leftTop := numerator * leftScale.
    rightTop := other numerator * rightScale.
    bottom := denominator * leftScale.
    (subtract = true) ifTrue: [ ^Fraction reducedNumerator: leftTop - rightTop denominator: bottom ].
    ^Fraction reducedNumerator: leftTop + rightTop denominator: bottom
