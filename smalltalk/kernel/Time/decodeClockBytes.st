Time class>>decodeClockBytes: bytes
    | value index |
    value := 0.
    index := 4.
    [ true ] whileTrue: [
        (index = 0) ifTrue: [ ^value ].
        value := (value * 256) + (bytes basicAt: index).
        index := index - 1 ]
