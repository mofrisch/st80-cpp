PositionableStream>>readNext
    (self atEnd) ifTrue: [ ^nil ].
    position := position + 1.
    ^collection at: position
