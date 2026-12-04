Time class>>timeWords
    | bytes result index |
    bytes := ByteArray new: 4.
    self secondClockInto: bytes.
    result := ByteArray new: 4.
    index := 1.
    [ true ] whileTrue: [
        (index > 4) ifTrue: [ ^result ].
        result basicAt: index put: (bytes basicAt: 5 - index).
        index := index + 1 ]
