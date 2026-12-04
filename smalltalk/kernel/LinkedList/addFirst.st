LinkedList>>addFirst: aLink
    self checkLink: aLink.
    (self isEmpty) ifTrue: [ ^self addOnly: aLink ].
    aLink nextLink: firstLink.
    firstLink := aLink.
    ^aLink
