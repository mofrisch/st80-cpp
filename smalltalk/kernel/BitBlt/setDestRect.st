BitBlt>>destRect: aRectangle
    self destOrigin: aRectangle origin.
    width := aRectangle width.
    height := aRectangle height.
    ^self
