BitBlt>>stepBy: aPoint ifNegative: potential wrapAt: majorSteps
    (potential >= 0) ifTrue: [ ^potential ].
    self stepBy: aPoint.
    ^potential + majorSteps
