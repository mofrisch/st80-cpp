BitBlt>>drawOrderedFrom: startPoint to: stopPoint
    | start delta |
    width := sourceForm width.
    height := sourceForm height.
    start := (startPoint + sourceForm offset) rounded.
    self destOrigin: start.
    delta := (stopPoint - startPoint) rounded.
    ^self drawLoopX: delta x Y: delta y
