Set>>add: item
    (self includes: item) ifTrue: [ ^item ].
    ^self appendElement: item
