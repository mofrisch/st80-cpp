Point>>/ scale
    | scalePoint |
    scalePoint := scale asPoint.
    ^Point x: (x / scalePoint x) y: (y / scalePoint y)
