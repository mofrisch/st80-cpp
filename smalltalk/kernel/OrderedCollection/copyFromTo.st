OrderedCollection>>copyFrom: first to: last
    | result index |
    result := self emptyCopyWithCapacity: last - first + 1.
    index := first.
    [ index <= last ] whileTrue: [
        result add: (self at: index).
        index := index + 1 ].
    ^result
