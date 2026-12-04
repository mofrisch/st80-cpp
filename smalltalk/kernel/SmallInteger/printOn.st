SmallInteger>>printOn: stream
    | quotient digit |
    (self < 0) ifTrue: [ ^self printNegativeOn: stream ].
    (self < 10) ifTrue: [ ^self printDigitOn: stream ].
    quotient := self // 10.
    quotient printOn: stream.
    digit := self \\ 10.
    ^digit printDigitOn: stream
