Character>>printString
    | buffer dollar byte |
    buffer := ByteWriteBuffer new.
    dollar := 36.
    buffer nextPutByte: dollar.
    byte := self asciiValue.
    buffer nextPutByte: byte.
    ^buffer contents
