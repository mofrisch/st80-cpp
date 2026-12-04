Point>>round: coordinate toGrid: spacing
    (spacing = 0) ifTrue: [ ^0 ].
    ^coordinate roundTo: spacing
