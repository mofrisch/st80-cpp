LinkedList>>addLast: aLink
    self checkLink: aLink.
    (self isEmpty) ifTrue: [ ^self addOnly: aLink ].
    lastLink nextLink: aLink.
    lastLink := aLink.
    ^aLink
