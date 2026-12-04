SortedCollection>>element: item sortsBefore: current
    (sortBlock == nil) ifTrue: [ ^item <= current ].
    ^sortBlock value: item value: current
