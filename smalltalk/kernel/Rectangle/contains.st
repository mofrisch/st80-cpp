Rectangle>>contains: aRectangle
    ^(origin <= aRectangle origin) & (aRectangle corner <= corner)
