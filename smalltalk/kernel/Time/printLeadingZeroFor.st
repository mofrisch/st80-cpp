Time>>printLeadingZeroFor: number on: stream
    stream nextPutByte: 48.
    ^number printOn: stream
