Point>>= aPoint
    (self species == aPoint species) ifTrue: [ ^self equalCoordinates: aPoint ].
    ^false
