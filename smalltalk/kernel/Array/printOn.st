Array>>printOn: stream
    | index limit item |
    stream nextPutByte: 40.
    index := 1.
    limit := self size.
    [ (index <= limit) ] whileTrue: [
        item := self at: index.
        stream writeString: item printString.
        stream nextPutByte: 32.
        index := index + 1 ].
    stream nextPutByte: 41.
    ^self
