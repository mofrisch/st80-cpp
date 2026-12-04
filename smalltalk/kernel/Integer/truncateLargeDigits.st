Integer>>truncateLargeDigits
    | length value |
    length := self normalizedDigitLength.
    (length < self digitLength) ifTrue: [ ^self shortenDigitsTo: length ].
    (length > SmallInteger maxBytes) ifTrue: [ ^self ].
    ((self digitAt: SmallInteger maxBytes) > 127) ifTrue: [ ^self truncateBoundaryDigits ].
    value := self negativeIntegerFromDigits: length.
    (self negative) ifTrue: [ ^value ].
    ^value negated
