Collection>>select: predicate
    | result |
    result := self species new.
    self do: [ :element | (predicate value: element) ifTrue: [ result add: element ] ].
    ^result
