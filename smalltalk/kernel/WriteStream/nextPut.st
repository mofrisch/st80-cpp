WriteStream>>nextPut: item
    (position = writeLimit) ifTrue: [ ^self growAndPut: item ].
    position := position + 1.
    collection at: position put: item.
    (position <= readLimit) ifTrue: [ ^item ].
    readLimit := position.
    ^item
