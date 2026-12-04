Fraction>>printOn: stream
    stream nextPutByte: 40.
    numerator printOn: stream.
    stream nextPutByte: 47.
    denominator printOn: stream.
    ^stream nextPutByte: 41
