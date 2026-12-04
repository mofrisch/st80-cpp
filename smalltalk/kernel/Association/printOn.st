Association>>printOn: stream
    key printOn: stream.
    stream writeString: '->'.
    value printOn: stream.
    ^self
