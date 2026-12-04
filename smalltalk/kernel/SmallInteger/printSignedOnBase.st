SmallInteger>>printSignedOn: stream base: radix
    stream nextPutByte: 45.
    ^self printMagnitudeOn: stream base: radix
