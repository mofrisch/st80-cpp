Text>>emphasisAt: index
    (self size = 0) ifTrue: [ ^1 ].
    ^runs at: index
