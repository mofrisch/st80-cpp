Collection>>detect: predicate ifNone: ifNone
    self do: [ :element | (predicate value: element) ifTrue: [ ^element ] ].
    ^ifNone value
