LargePositiveInteger>>highBit
    | length digit |
    length := self normalizedDigitLength.
    (length = 0) ifTrue: [ ^0 ].
    digit := self digitAt: length.
    ^(8 * (length - 1)) + digit highBit
