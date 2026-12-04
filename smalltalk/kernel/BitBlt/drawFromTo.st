BitBlt>>drawFrom: startPoint to: stopPoint
    "Order the endpoints so the raster is independent of which one is given first."
    ((startPoint y < stopPoint y) | ((startPoint y = stopPoint y) & (startPoint x <= stopPoint x))) ifTrue: [
        ^self drawOrderedFrom: startPoint to: stopPoint ].
    ^self drawOrderedFrom: stopPoint to: startPoint
