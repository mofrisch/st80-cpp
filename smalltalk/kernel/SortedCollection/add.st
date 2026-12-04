SortedCollection>>add: item
    | slot current |
    slot := firstIndex.
    [ slot <= lastIndex ] whileTrue: [
        current := self basicAt: slot.
        (self element: item sortsBefore: current) ifTrue: [ ^self insert: item before: slot ].
        slot := slot + 1 ].
    ^self insert: item before: slot
