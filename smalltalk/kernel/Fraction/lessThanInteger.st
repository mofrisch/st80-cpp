Fraction>>lessThanInteger: anInteger
    | value |
    value := anInteger truncated.
    (value isKindOf: SmallInteger) ifTrue: [ ^self < value asFraction ].
    ^anInteger positive
