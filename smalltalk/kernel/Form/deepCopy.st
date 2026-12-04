Form>>deepCopy
    ^self class basicNew extent: self extent offset: self offset deepCopy bits: (bits copyFrom: 1 to: bits size)
