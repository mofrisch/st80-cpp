Integer>>quotientWithInteger: divisor
    | dividend denominator |
    dividend := self divisionOperand.
    denominator := divisor divisionOperand.
    (denominator = 0) ifTrue: [ ^self error: 'invalid or out-of-range SmallInteger quotient' ].
    ((dividend = SmallInteger minVal) & (denominator = -1)) ifTrue: [
        ^self error: 'invalid or out-of-range SmallInteger quotient' ].
    ^dividend quo: denominator
