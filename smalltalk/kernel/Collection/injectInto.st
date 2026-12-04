Collection>>inject: initial into: aBlock
    | result |
    result := initial.
    self do: [ :element | result := aBlock value: result value: element ].
    ^result
