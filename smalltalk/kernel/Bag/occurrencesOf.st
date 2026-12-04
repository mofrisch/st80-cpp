Bag>>occurrencesOf: item
    (contents includesKey: item) ifTrue: [ ^contents at: item ].
    ^0
