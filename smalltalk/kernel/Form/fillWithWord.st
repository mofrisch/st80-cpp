Form>>fillWithWord: word
    | rowWords tailMask count index |
    rowWords := self numberOfWordsForWidth: width.
    tailMask := self maskForTailWidth: (width \\ 16).
    index := 0.
    count := bits size.
    [index < count] whileTrue: [
        index := index + 1.
        self fillWord: index with: word rowWords: rowWords tailMask: tailMask ].
    ^self
