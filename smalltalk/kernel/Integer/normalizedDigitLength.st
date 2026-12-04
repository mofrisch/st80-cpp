Integer>>normalizedDigitLength
    | length |
    length := self digitLength.
    [ true ] whileTrue: [
        (length = 0) ifTrue: [ ^0 ].
        ((self digitAt: length) ~= 0) ifTrue: [ ^length ].
        length := length - 1 ]
