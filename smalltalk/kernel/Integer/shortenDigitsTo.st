Integer>>shortenDigitsTo: length
    ^(self copyto: (self class new: length)) truncated
