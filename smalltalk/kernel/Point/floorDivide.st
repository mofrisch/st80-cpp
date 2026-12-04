Point>>// delta
    | deltaPoint |
    deltaPoint := delta asPoint.
    ^Point x: (x // deltaPoint x) y: (y // deltaPoint y)
