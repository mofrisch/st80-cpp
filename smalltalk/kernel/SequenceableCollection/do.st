SequenceableCollection>>do: aBlock
    | index limit |
    index := 1.
    limit := self size.
    [ index <= limit ] whileTrue: [
        aBlock value: (self at: index).
        index := index + 1 ].
    ^self
