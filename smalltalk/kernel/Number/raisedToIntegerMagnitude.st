Number>>raisedToIntegerMagnitude: negativeExponent
    | half product |
    (negativeExponent = 0) ifTrue: [ ^1 ].
    half := self raisedToIntegerMagnitude: (negativeExponent quo: 2).
    product := half * half.
    (negativeExponent odd) ifTrue: [ ^product * self ].
    ^product
