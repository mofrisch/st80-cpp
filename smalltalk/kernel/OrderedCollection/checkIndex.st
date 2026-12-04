OrderedCollection>>checkIndex: index
    (index < 1) ifTrue: [ ^self error: 'Collection index out of bounds' ].
    (index > self size) ifTrue: [ ^self error: 'Collection index out of bounds' ].
    ^firstIndex + index - 1
