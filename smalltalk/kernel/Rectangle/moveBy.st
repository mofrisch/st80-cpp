Rectangle>>moveBy: delta
    ^self origin: (origin + delta) corner: (corner + delta)
