Point>>printOn: stream
    x printOn: stream.
    stream nextPutByte: 64.
    y printOn: stream.
    ^self
