Rectangle>>areasOutside: aRectangle
    (self intersects: aRectangle) ifTrue: [ ^self stripsOutside: (self intersect: aRectangle) ].
    ^Array with: self
