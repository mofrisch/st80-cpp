Integer>>multiplyDigitAt: index by: other width: width into: result
    | digit otherIndex outputIndex product carry |
    digit := self digitAt: index.
    otherIndex := 1.
    outputIndex := index.
    carry := 0.
    [ true ] whileTrue: [
        (otherIndex > width) ifTrue: [ ^result digitAt: outputIndex put: carry ].
        product := (digit * (other digitAt: otherIndex)) + (result digitAt: outputIndex) + carry.
        result digitAt: outputIndex put: product \\ 256.
        carry := product // 256.
        otherIndex := otherIndex + 1.
        outputIndex := outputIndex + 1 ]
