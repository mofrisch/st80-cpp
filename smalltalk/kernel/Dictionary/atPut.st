Dictionary>>at: key put: value
    | index association |
    index := self findIndex: key.
    (index = 0) ifTrue: [ ^self addKey: key value: value ].
    association := self basicAt: index.
    association value: value.
    ^value
