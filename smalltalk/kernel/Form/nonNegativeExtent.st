Form>>nonNegativeExtent: extentPoint
    (extentPoint >= (0 @ 0)) ifTrue: [ ^extentPoint ].
    ^0 @ 0
