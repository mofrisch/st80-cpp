Form>>valueAt: aPoint put: pixel
    | bounds |
    bounds := self boundingBox.
    (bounds containsPoint: aPoint) ifTrue: [ ^self setPixel: pixel at: aPoint ].
    ^self
