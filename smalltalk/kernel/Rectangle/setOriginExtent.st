Rectangle>>origin: originPoint extent: extentPoint
    ^self origin: originPoint corner: (originPoint + extentPoint)
