Integer>>digitAt: index
    (index > self digitLength) ifTrue: [ ^0 ].
    ^self basicAt: index
