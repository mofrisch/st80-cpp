Bag>>add: item withOccurrences: count
    (count < 1) ifTrue: [ ^self error: 'Expected a positive occurrence count' ].
    contents at: item put: (self occurrencesOf: item) + count.
    ^item
