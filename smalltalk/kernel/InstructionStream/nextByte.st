InstructionStream>>nextByte
    | byte |
    (self atEnd) ifTrue: [ ^nil ].
    byte := self method bytecodeAt: pc.
    pc := pc + 1.
    ^byte
