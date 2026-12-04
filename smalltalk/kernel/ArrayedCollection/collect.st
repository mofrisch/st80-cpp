ArrayedCollection>>collect: aBlock
    | result index limit |
    limit := self size.
    result := self species new: limit.
    index := 1.
    [ index <= limit ] whileTrue: [
        result at: index put: (aBlock value: (self at: index)).
        index := index + 1 ].
    ^result
