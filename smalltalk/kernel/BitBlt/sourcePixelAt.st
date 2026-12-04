BitBlt>>sourcePixelAt: aPoint
    (sourceForm == nil) ifTrue: [ ^1 ].
    ^sourceForm pixelValueAt: aPoint
