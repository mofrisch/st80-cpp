Integer>>divisionOperand
    | integer |
    integer := self truncated.
    (integer isKindOf: SmallInteger) ifTrue: [ ^integer ].
    ^self error: 'wide integer division is unavailable'
