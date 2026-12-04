Integer>>addDigitMagnitude: other withSign: sign
    | result index last sum carry |
    last := (self normalizedDigitLength max: other normalizedDigitLength) + 1.
    result := self newDigits: last withSign: sign.
    index := 1.
    carry := 0.
    [ true ] whileTrue: [
        (index > last) ifTrue: [ ^result truncated ].
        sum := (self digitAt: index) + (other digitAt: index) + carry.
        result digitAt: index put: sum \\ 256.
        carry := sum // 256.
        index := index + 1 ]
