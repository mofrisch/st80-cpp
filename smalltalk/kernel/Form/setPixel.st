Form>>setPixel: pixel at: aPoint
    | index word mask |
    index := self wordIndexAt: aPoint.
    word := bits at: index.
    mask := self wordMaskAt: aPoint.
    (pixel = 0) ifTrue: [ ^self clearBit: mask inWord: word at: index ].
    bits at: index put: (word bitOr: mask).
    ^self
