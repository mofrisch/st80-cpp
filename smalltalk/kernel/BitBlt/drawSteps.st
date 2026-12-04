BitBlt>>drawSteps: majorSteps minorSteps: minorSteps majorStep: majorStep minorStep: minorStep
    "Bresenham's error term decides when to step on the minor axis."
    | potential remaining |
    potential := majorSteps // 2.
    remaining := majorSteps.
    [remaining > 0] whileTrue: [
        self stepBy: majorStep.
        potential := self stepBy: minorStep ifNegative: (potential - minorSteps) wrapAt: majorSteps.
        self copyBits.
        remaining := remaining - 1 ].
    ^self
