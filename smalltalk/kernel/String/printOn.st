String>>printOn: stream
    | index count byte quote |
    quote := 39.
    stream nextPutByte: quote.
    index := 0.
    count := self size.
    [ true ] whileTrue: [
        (index = count) ifTrue: [ ^stream nextPutByte: quote ].
        index := index + 1.
        byte := self byteAt: index.
        stream nextPutQuotedByte: byte ]
