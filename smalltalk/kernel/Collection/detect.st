Collection>>detect: predicate
    ^self detect: predicate ifNone: [ self error: 'Element not found' ]
