Point>>truncatedGrid: aPoint
    ^Point x: (x truncateTo: aPoint x) y: (y truncateTo: aPoint y)
