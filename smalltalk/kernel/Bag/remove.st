Bag>>remove: item
    | count |
    count := self occurrencesOf: item.
    (count = 0) ifTrue: [ ^self error: 'Element not found' ].
    (count = 1) ifTrue: [ ^self removeLastOccurrenceOf: item ].
    contents at: item put: count - 1.
    ^item
