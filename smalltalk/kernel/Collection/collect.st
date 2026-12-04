Collection>>collect: aBlock
    | result |
    result := self species new.
    self do: [ :element | result add: (aBlock value: element) ].
    ^result
