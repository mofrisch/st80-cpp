ArrayedCollection>>atAllPut: value
    | index limit |
    index := 1.
    limit := self size.
    [ (index <= limit) ] whileTrue: [
        self at: index put: value.
        index := index + 1 ].
    ^self
