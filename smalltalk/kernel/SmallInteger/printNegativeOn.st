SmallInteger>>printNegativeOn: stream
    | minus quotient digit zero |
    minus := 45.
    stream nextPutByte: minus.
    quotient := self // -10.
    digit := self \\ -10.
    zero := 0.
    digit := zero - digit.
    (quotient = 0) ifTrue: [ ^digit printDigitOn: stream ].
    quotient printOn: stream.
    ^digit printDigitOn: stream
