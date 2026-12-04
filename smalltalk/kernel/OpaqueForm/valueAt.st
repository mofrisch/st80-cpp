OpaqueForm>>valueAt: aPoint
    | mask pixel |
    mask := shape valueAt: aPoint.
    pixel := figure valueAt: aPoint.
    (mask = 1) ifTrue: [ ^pixel ].
    ^pixel + 2
