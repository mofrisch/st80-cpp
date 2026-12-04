Form>>fillWord: index with: word rowWords: rowWords tailMask: tailMask
    | column |
    column := index \\ rowWords.
    (column = 0) ifTrue: [ ^self fillLastWord: index with: word tailMask: tailMask ].
    ^bits at: index put: word
