EvaluationError>>printString
    | stream |
    stream := ByteWriteBuffer new.
    stream writeString: 'Error: '.
    stream writeString: message.
    ^stream contents
