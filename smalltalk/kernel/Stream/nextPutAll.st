Stream>>nextPutAll: items
    | index |
    index := 1.
    [ index <= items size ] whileTrue: [
        self nextPut: (items at: index).
        index := index + 1 ].
    ^items
