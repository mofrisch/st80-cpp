WriteStream>>writeString: text
    | index count byte |
    index := 0.
    count := text size.
    [ true ] whileTrue: [
        (index = count) ifTrue: [ ^text ].
        index := index + 1.
        byte := text byteAt: index.
        self nextPutByte: byte ]
