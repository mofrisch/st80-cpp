Number>>raisedToInteger: exponent
    | magnitude |
    magnitude := exponent negativeMagnitude.
    (exponent < 0) ifTrue: [ ^self reciprocal raisedToIntegerMagnitude: magnitude ].
    ^self raisedToIntegerMagnitude: magnitude
