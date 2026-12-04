ByteWriteBuffer>>readLineFrom: input
    | byte |
    byte := input nextByte.
    (byte == nil) ifTrue: [ ^byte ].
    [ true ] whileTrue: [
        (byte = 10) ifTrue: [ ^self contents ].
        self nextPutByte: byte.
        byte := input nextByte.
        (byte == nil) ifTrue: [ ^self contents ] ]
