Dictionary>>associationAt: key
    | index |
    index := self findIndex: key.
    (index = 0) ifTrue: [ ^self error: 'Key not found' ].
    ^self basicAt: index
