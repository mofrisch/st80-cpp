Form>>wordMaskAt: aPoint
    ^1 bitShift: (15 - (aPoint x \\ 16))
