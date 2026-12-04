ByteWriteBuffer>>nextPut: character
    self nextPutByte: character asciiValue.
    ^character
