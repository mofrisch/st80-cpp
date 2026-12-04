BitBlt>>drawLoopX: xDelta Y: yDelta
    | xSteps ySteps xStep yStep |
    xSteps := xDelta abs.
    ySteps := yDelta abs.
    xStep := xDelta sign @ 0.
    yStep := 0 @ yDelta sign.
    self copyBits.
    (xSteps > ySteps) ifTrue: [
        ^self drawSteps: xSteps minorSteps: ySteps majorStep: xStep minorStep: yStep ].
    ^self drawSteps: ySteps minorSteps: xSteps majorStep: yStep minorStep: xStep
