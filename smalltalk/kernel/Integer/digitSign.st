Integer>>digitSign
    (self normalizedDigitLength = 0) ifTrue: [ ^0 ].
    (self negative) ifTrue: [ ^-1 ].
    ^1
