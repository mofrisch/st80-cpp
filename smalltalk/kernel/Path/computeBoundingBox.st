Path>>computeBoundingBox
    | lower upper index count vertex |
    lower := self first.
    upper := lower.
    index := 1.
    count := self size.
    [index < count] whileTrue: [
        index := index + 1.
        vertex := self at: index.
        lower := lower min: vertex.
        upper := upper max: vertex ].
    ^Rectangle origin: lower corner: upper
