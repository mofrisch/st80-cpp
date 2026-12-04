Integer>>negativeIntegerFromDigits: length
    | index value |
    index := length.
    value := 0.
    [ true ] whileTrue: [
        (index = 0) ifTrue: [ ^value ].
        value := (value * 256) - (self digitAt: index).
        index := index - 1 ]
