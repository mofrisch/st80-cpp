Circle>>computeBoundingBox
    | brush diameter |
    brush := self form.
    diameter := radius * 2.
    ^Rectangle origin: (center - radius + brush offset) extent: (brush extent + diameter)
