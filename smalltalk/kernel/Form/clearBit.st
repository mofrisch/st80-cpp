Form>>clearBit: mask inWord: word at: index
    bits at: index put: (word bitAnd: mask bitInvert).
    ^self
