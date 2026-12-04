Form>>pixelValueAt: aPoint
    | word mask |
    word := bits at: (self wordIndexAt: aPoint).
    mask := self wordMaskAt: aPoint.
    ((word bitAnd: mask) = 0) ifTrue: [ ^0 ].
    ^1
