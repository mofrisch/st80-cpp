Form>>valueAt: aPoint
    | bounds |
    bounds := self boundingBox.
    (bounds containsPoint: aPoint) ifTrue: [ ^self pixelValueAt: aPoint ].
    ^0
