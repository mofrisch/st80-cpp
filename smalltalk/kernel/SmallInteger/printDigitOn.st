SmallInteger>>printDigitOn: stream
    | byte |
    byte := self + 48.
    ^stream nextPutByte: byte
