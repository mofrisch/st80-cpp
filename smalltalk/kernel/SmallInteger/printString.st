SmallInteger>>printString
    | buffer |
    buffer := ByteWriteBuffer new.
    self printOn: buffer.
    ^buffer contents
