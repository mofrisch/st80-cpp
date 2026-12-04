Form>>extent: extentPoint offset: offsetPoint
    | normalized rowWords |
    normalized := self nonNegativeExtent: extentPoint.
    rowWords := self numberOfWordsForWidth: normalized x.
    ^self extent: normalized offset: offsetPoint bits: (Bitmap new: (rowWords * normalized y))
