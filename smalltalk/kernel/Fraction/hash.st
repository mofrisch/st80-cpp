Fraction>>hash
    | divisor top bottom |
    divisor := numerator gcd: denominator.
    top := numerator quo: divisor.
    bottom := denominator quo: divisor.
    (bottom = 1) ifTrue: [ ^top hash ].
    ^top hash bitXor: bottom hash
