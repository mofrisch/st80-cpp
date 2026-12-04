Rectangle>>intersect: aRectangle
    ^Rectangle origin: (origin max: aRectangle origin) corner: (corner min: aRectangle corner)
