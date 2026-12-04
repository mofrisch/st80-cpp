Integer>>divideDigitsBy: radix into: quotient
    | index remaining partial |
    index := self normalizedDigitLength.
    remaining := 0.
    [ true ] whileTrue: [
        (index = 0) ifTrue: [ ^remaining ].
        partial := (remaining * 256) + (self digitAt: index).
        quotient digitAt: index put: partial // radix.
        remaining := partial \\ radix.
        index := index - 1 ]
