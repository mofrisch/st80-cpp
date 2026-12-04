Date>>printOn: stream
    self dayOfMonth printOn: stream.
    stream nextPutByte: 32.
    stream writeString: self monthName asString.
    stream nextPutByte: 32.
    ^year printOn: stream
