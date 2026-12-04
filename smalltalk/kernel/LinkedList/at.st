LinkedList>>at: index
    | link remaining |
    ((index isKindOf: SmallInteger) not) ifTrue: [ ^self error: 'LinkedList index out of bounds' ].
    (index < 1) ifTrue: [ ^self error: 'LinkedList index out of bounds' ].
    remaining := index.
    link := firstLink.
    [ (remaining > 1) ] whileTrue: [
        (link isNil) ifTrue: [ ^self error: 'LinkedList index out of bounds' ].
        link := link nextLink.
        remaining := remaining - 1 ].
    (link isNil) ifTrue: [ ^self error: 'LinkedList index out of bounds' ].
    ^link
