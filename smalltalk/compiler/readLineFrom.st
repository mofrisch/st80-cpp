readLineFrom: input
    | byte |
    [ true ] whileTrue: [
        byte := input nextByte.
        (byte == nil) ifTrue: [ ^self contents ].
        (byte = 10) ifTrue: [ ^self contents ].
        self nextPutByte: byte ]
