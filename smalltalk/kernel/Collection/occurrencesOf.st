Collection>>occurrencesOf: item
    | count |
    count := 0.
    self do: [ :element | (item = element) ifTrue: [ count := count + 1 ] ].
    ^count
