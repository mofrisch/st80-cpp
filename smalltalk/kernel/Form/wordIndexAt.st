Form>>wordIndexAt: aPoint
    "Each scan line starts on a word boundary, including partial last words."
    | rowWords |
    rowWords := self numberOfWordsForWidth: width.
    ^(aPoint y * rowWords) + (aPoint x // 16) + 1
