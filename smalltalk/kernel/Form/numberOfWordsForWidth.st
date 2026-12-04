Form>>numberOfWordsForWidth: pixelWidth
    (pixelWidth = 0) ifTrue: [ ^0 ].
    ^(pixelWidth - 1 // 16) + 1
