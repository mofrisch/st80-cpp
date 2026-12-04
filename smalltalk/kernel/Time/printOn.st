Time>>printOn: stream
    self twelveHour printOn: stream.
    stream nextPutByte: 58.
    self printTwoDigits: minutes on: stream.
    stream nextPutByte: 58.
    self printTwoDigits: seconds on: stream.
    ^stream writeString: self periodSuffix
