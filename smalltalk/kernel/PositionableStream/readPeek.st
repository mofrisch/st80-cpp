PositionableStream>>readPeek
    (self atEnd) ifTrue: [ ^nil ].
    ^collection at: position + 1
