printString
    | buffer |
    buffer := ByteWriteBuffer new.
    self printDigitOn: buffer.
    ^buffer contents
