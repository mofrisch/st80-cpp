Time>>twelveHour
    (hours < 1) ifTrue: [ ^12 ].
    (hours > 12) ifTrue: [ ^hours - 12 ].
    ^hours
