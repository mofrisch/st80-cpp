Rectangle>>translateBy: delta
    ^Rectangle origin: (origin + delta) corner: (corner + delta)
