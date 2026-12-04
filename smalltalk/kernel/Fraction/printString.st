Fraction>>printString
    | stream |
    stream := ByteWriteBuffer new.
    self printOn: stream.
    ^stream contents
