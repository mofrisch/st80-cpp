Integer>>subtractDigitMagnitude: other withSign: sign
    | result index last difference borrow |
    last := self normalizedDigitLength.
    result := self newDigits: last withSign: sign.
    index := 1.
    borrow := 0.
    [ true ] whileTrue: [
        (index > last) ifTrue: [ ^result truncated ].
        difference := (self digitAt: index) - (other digitAt: index) + borrow.
        result digitAt: index put: difference \\ 256.
        borrow := difference // 256.
        index := index + 1 ]
