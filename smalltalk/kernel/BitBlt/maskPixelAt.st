BitBlt>>maskPixelAt: aPoint
    | tileWidth tileHeight |
    (halftoneForm == nil) ifTrue: [ ^1 ].
    tileWidth := halftoneForm width.
    tileHeight := halftoneForm height.
    ((tileWidth < 1) | (tileHeight < 1)) ifTrue: [ ^self error: 'Empty BitBlt halftone' ].
    ^halftoneForm pixelValueAt: ((aPoint x \\ tileWidth) @ (aPoint y \\ tileHeight))
