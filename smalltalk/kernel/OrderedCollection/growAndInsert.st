OrderedCollection>>growAndInsert: item before: slot
    | replacement index |
    replacement := self emptyCopyWithCapacity: self basicSize * 2 + 1.
    index := firstIndex.
    [ index <= lastIndex ] whileTrue: [
        replacement basicAt: index put: (self basicAt: index).
        index := index + 1 ].
    replacement setLastIndex: lastIndex.
    self become: replacement.
    ^self insert: item before: slot
