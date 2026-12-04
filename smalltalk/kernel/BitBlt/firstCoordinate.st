BitBlt>>firstCoordinateFrom: start until: end step: step
    (step < 0) ifTrue: [ ^end - 1 ].
    ^start
