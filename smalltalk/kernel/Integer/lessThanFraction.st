Integer>>lessThanFraction: aNumber
    | value |
    value := self truncated.
    (value isKindOf: SmallInteger) ifTrue: [ ^value asFraction < aNumber ].
    ^self negative
