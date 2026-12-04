Dictionary>>removeKey: key
    | index association |
    index := self findIndex: key.
    (index = 0) ifTrue: [ ^self error: 'Key not found' ].
    association := self removeElementAt: index.
    ^association value
