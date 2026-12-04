Rectangle>>insetOriginBy: originDelta cornerBy: cornerDelta
    ^Rectangle origin: (origin + originDelta) corner: (corner - cornerDelta)
