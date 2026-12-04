InfiniteForm>>computeBoundingBox
    | upper |
    upper := SmallInteger maxVal.
    ^Rectangle origin: (0 @ 0) corner: (upper @ upper)
