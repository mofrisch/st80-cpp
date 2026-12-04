Object>>readByteFrom: input
    | byte |
    byte := input nextByte.
    ^byte
