runFrom: input
    | buffer line value text lineFeed |
    lineFeed := 10.
    [ true ] whileTrue: [
        buffer := ByteWriteBuffer new.
        line := buffer readLineFrom: input.
        (line == nil) ifTrue: [ ^line ].
        value := line evaluate.
        text := value printString.
        self writeString: text.
        self nextPutByte: lineFeed ]
