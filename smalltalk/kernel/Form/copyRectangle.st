Form>>copy: destinationRect from: sourceOrigin in: source rule: rule
    | sourceRect |
    sourceRect := Rectangle origin: sourceOrigin extent: destinationRect extent.
    ^self copyBits: sourceRect from: source at: destinationRect origin clippingBox: self boundingBox rule: rule mask: nil
