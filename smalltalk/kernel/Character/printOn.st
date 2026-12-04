Character>>printOn: stream
    stream nextPutByte: 36.
    ^stream nextPutByte: self asciiValue
