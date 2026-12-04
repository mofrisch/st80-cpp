SmallInteger>>digitAt: index
    | quotient |
    (index < 1) ifTrue: [ ^self error: 'digit index must be positive' ].
    (index > SmallInteger maxBytes) ifTrue: [ ^0 ].
    quotient := self negativeMagnitude quo: (1 bitShift: (index - 1) * 8).
    ^(quotient rem: 256) negated
