Fraction>>divide: other topDivisor: topDivisor
    | bottomDivisor top bottom |
    bottomDivisor := denominator gcd: other denominator.
    top := (numerator quo: topDivisor) * (other denominator quo: bottomDivisor).
    bottom := (denominator quo: bottomDivisor) * (other numerator quo: topDivisor).
    ^Fraction reducedNumerator: top denominator: bottom
