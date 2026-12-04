Form>>fill: aRectangle rule: rule mask: halftone
    ^self copyBits: ((0 @ 0) extent: aRectangle extent) from: nil at: aRectangle origin clippingBox: self boundingBox rule: rule mask: halftone
