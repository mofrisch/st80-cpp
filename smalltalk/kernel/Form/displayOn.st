Form>>displayOn: destination at: aPoint clippingBox: clip rule: rule mask: halftone
    destination copyBits: self boundingBox from: self at: (aPoint + self offset) clippingBox: clip rule: rule mask: halftone.
    ^self
