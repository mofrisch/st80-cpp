Fraction>>equalFraction: other
    | leftCommon rightCommon leftTop rightTop |
    leftCommon := numerator gcd: denominator.
    rightCommon := other numerator gcd: other denominator.
    leftTop := numerator quo: leftCommon.
    rightTop := other numerator quo: rightCommon.
    (leftTop ~= rightTop) ifTrue: [ ^false ].
    ^(denominator quo: leftCommon) = (other denominator quo: rightCommon)
