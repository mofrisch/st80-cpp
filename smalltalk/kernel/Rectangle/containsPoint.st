Rectangle>>containsPoint: aPoint
    "The top and left edges are included. The bottom and right edges are excluded."
    ^(origin <= aPoint) & (aPoint < corner)
