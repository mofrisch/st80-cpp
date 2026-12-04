OrderedCollection>>addLast: item
    ^self insert: item before: lastIndex + 1
