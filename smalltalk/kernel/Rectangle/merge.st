Rectangle>>merge: aRectangle
    ^Rectangle origin: (origin min: aRectangle origin) corner: (corner max: aRectangle corner)
