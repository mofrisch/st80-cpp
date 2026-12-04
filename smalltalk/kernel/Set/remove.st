Set>>remove: item
    | index |
    index := self findIndex: item.
    (index = 0) ifTrue: [ ^self error: 'Element not found' ].
    ^self removeElementAt: index
