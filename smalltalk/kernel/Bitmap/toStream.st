Bitmap>>toStream: aStream
    | index limit word |
    "Write the high byte first, regardless of the host word order."
    index := 1.
    limit := self size.
    [ (index <= limit) ] whileTrue: [
        word := self at: index.
        aStream nextPut: (word bitShift: -8).
        aStream nextPut: (word bitAnd: 255).
        index := index + 1 ].
    ^self
