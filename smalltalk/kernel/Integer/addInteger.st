Integer>>addInteger: other withSign: sign
    | selfSign |
    selfSign := self digitSign.
    (selfSign = sign) ifTrue: [ ^self addDigitMagnitude: other withSign: sign ].
    ((self digitCompare: other) < 0) ifTrue: [ ^other subtractDigitMagnitude: self withSign: sign ].
    ^self subtractDigitMagnitude: other withSign: selfSign
