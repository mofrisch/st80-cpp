Rectangle>>intersects: aRectangle
    ^(origin max: aRectangle origin) < (corner min: aRectangle corner)
