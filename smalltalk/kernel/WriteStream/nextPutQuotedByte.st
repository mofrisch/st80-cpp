WriteStream>>nextPutQuotedByte: byte
    self nextPutByte: byte.
    (byte = 39) ifTrue: [ ^self nextPutByte: byte ].
    ^byte
