BitBlt>>clipRect: aRectangle
    clipX := aRectangle left.
    clipY := aRectangle top.
    clipWidth := aRectangle width.
    clipHeight := aRectangle height.
    ^self
