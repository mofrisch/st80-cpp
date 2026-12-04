Rectangle>>= aRectangle
    (self species == aRectangle species) ifTrue: [ ^self equalCorners: aRectangle ].
    ^false
