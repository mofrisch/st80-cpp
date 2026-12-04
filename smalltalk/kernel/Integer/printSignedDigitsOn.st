Integer>>printSignedDigitsOn: stream base: radix
    stream nextPutByte: 45.
    ^self printDigitsOn: stream base: radix
