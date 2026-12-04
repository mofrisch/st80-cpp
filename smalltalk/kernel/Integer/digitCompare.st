Integer>>digitCompare: other
    | index otherLength left right |
    index := self normalizedDigitLength.
    otherLength := other normalizedDigitLength.
    (index < otherLength) ifTrue: [ ^-1 ].
    (index > otherLength) ifTrue: [ ^1 ].
    [ true ] whileTrue: [
        (index = 0) ifTrue: [ ^0 ].
        left := self digitAt: index.
        right := other digitAt: index.
        (left < right) ifTrue: [ ^-1 ].
        (left > right) ifTrue: [ ^1 ].
        index := index - 1 ]
