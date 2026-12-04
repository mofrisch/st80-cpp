Fraction>>equalInteger: anInteger
    | value |
    value := anInteger truncated.
    (value isKindOf: SmallInteger) ifTrue: [ ^self equalFraction: value asFraction ].
    ^false
