Integer>>lcm: anotherInteger
    (self = 0) ifTrue: [ ^0 ].
    (anotherInteger = 0) ifTrue: [ ^0 ].
    ^((self quo: (self gcd: anotherInteger)) * anotherInteger) abs
