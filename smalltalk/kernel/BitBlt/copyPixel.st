BitBlt>>copyPixelAt: target delta: delta
    | source mask previous result |
    source := self sourcePixelAt: (target + delta).
    mask := self maskPixelAt: target.
    previous := destForm pixelValueAt: target.
    (combinationRule = 16) ifTrue: [ ^self paintAt: target source: source mask: mask previous: previous ].
    result := self merge: (source bitAnd: mask) with: previous.
    ^destForm setPixel: result at: target
