Object>>skipXsFrom: input
    | byte |
    byte := input nextByte.
    [ byte = 120 ] whileTrue: [ byte := input nextByte ].
    ^byte
