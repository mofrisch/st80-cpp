OrderedCollection>>insert: item before: slot
    | index previous |
    (lastIndex = self basicSize) ifTrue: [ ^self growAndInsert: item before: slot ].
    index := lastIndex.
    [ index >= slot ] whileTrue: [
        previous := self basicAt: index.
        self basicAt: index + 1 put: previous.
        index := index - 1 ].
    self basicAt: slot put: item.
    lastIndex := lastIndex + 1.
    ^item
