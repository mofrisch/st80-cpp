Integer>>printStringRadix: radix
    | stream |
    stream := ByteWriteBuffer new.
    self printOn: stream base: radix.
    ^stream contents
