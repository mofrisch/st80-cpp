TerminalInput>>next
    | byte |
    byte := self nextByte.
    (byte == nil) ifTrue: [ ^nil ].
    ^Character value: byte
