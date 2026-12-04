Integer>>multiplyInteger: other
    | sign result length width index |
    sign := self digitSign * other digitSign.
    (sign = 0) ifTrue: [ ^0 ].
    length := self normalizedDigitLength.
    width := other normalizedDigitLength.
    result := self newDigits: length + width withSign: sign.
    index := 1.
    [ true ] whileTrue: [
        (index > length) ifTrue: [ ^result truncated ].
        self multiplyDigitAt: index by: other width: width into: result.
        index := index + 1 ]
