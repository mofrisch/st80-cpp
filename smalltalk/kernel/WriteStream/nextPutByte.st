WriteStream>>nextPutByte: byte
    self nextPut: (Character value: byte).
    ^byte
