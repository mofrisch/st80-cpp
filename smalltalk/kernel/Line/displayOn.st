Line>>displayOn: destination at: aPoint clippingBox: clip rule: rule mask: halftone
    (self size < 2) ifTrue: [ ^self error: 'a line must have two points' ].
    destination drawLine: self form from: (self beginPoint + aPoint) to: (self endPoint + aPoint) clippingBox: clip rule: rule mask: halftone.
    ^self
