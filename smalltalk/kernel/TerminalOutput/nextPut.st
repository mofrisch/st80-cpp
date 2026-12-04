TerminalOutput>>nextPut: character
    self nextPutByte: character asciiValue.
    ^character
