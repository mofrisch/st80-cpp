Integer>>lastDigit
    (self digitLength = 0) ifTrue: [ ^0 ].
    ^self digitAt: self digitLength
