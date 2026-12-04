Point>>grid: aPoint
    ^Point x: (self round: x toGrid: aPoint x) y: (self round: y toGrid: aPoint y)
