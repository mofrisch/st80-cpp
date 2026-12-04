Integer>>hash
    | integer length value |
    integer := self truncated.
    (integer isKindOf: SmallInteger) ifTrue: [ ^integer hash ].
    length := integer normalizedDigitLength.
    value := 0.
    [ true ] whileTrue: [
        (length = 0) ifTrue: [ ^value ].
        value := ((value bitAnd: 16777215) * 31) + (integer digitAt: length).
        length := length - 1 ]
