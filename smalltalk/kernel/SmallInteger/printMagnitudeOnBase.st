SmallInteger>>printMagnitudeOn: stream base: radix
    "Keep the dividend nonpositive so the smallest SmallInteger is printable."
    | next last digit |
    next := self quo: radix.
    last := (self rem: radix) negated.
    digit := Character digitValue: last.
    (next = 0) ifTrue: [ ^stream nextPutByte: digit asciiValue ].
    next printMagnitudeOn: stream base: radix.
    ^stream nextPutByte: digit asciiValue
