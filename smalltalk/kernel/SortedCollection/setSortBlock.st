SortedCollection>>sortBlock: aBlock
    | replacement index |
    sortBlock := aBlock.
    (self isEmpty) ifTrue: [ ^self ].
    replacement := self emptyCopyWithCapacity: self basicSize.
    index := firstIndex.
    [ index <= lastIndex ] whileTrue: [
        replacement add: (self basicAt: index).
        index := index + 1 ].
    self become: replacement.
    ^self
