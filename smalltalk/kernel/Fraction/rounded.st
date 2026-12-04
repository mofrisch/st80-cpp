Fraction>>rounded
    | integer remainder distance |
    integer := numerator // denominator.
    remainder := numerator \\ denominator.
    distance := denominator - remainder.
    (remainder < distance) ifTrue: [ ^integer ].
    (distance < remainder) ifTrue: [ ^integer + 1 ].
    (numerator < 0) ifTrue: [ ^integer ].
    ^integer + 1
