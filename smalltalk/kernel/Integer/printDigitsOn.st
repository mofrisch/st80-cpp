Integer>>printDigitsOn: stream base: radix
    | quotient remainder digit |
    quotient := LargePositiveInteger new: self normalizedDigitLength.
    remainder := self divideDigitsBy: radix into: quotient.
    digit := Character digitValue: remainder.
    (quotient normalizedDigitLength = 0) ifTrue: [ ^stream nextPutByte: digit asciiValue ].
    quotient printDigitsOn: stream base: radix.
    ^stream nextPutByte: digit asciiValue
