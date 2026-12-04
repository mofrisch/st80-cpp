Fraction>>* aNumber
    | other leftCommon rightCommon top bottom |
    other := self coerce: aNumber.
    leftCommon := numerator gcd: other denominator.
    rightCommon := denominator gcd: other numerator.
    top := (numerator quo: leftCommon) * (other numerator quo: rightCommon).
    bottom := (denominator quo: rightCommon) * (other denominator quo: leftCommon).
    ^Fraction reducedNumerator: top denominator: bottom
