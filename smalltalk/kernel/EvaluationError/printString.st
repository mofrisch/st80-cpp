EvaluationError>>printString
    | stream |
    stream := ByteWriteBuffer new.
    stream writeString: 'Fehler: '.
    stream writeString: message.
    ^stream contents
