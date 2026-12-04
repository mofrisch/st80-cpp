PositionableStream>>position: index
    (index < 0) ifTrue: [ ^self error: 'Stream position out of bounds' ].
    (index > readLimit) ifTrue: [ ^self error: 'Stream position out of bounds' ].
    position := index.
    ^index
