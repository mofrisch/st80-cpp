Form>>drawLine: brush from: beginPoint to: endPoint clippingBox: clip rule: rule mask: halftone
    | blit |
    blit := BitBlt destForm: self sourceForm: brush halftoneForm: halftone combinationRule: rule destOrigin: beginPoint sourceOrigin: (0 @ 0) extent: brush extent clipRect: clip.
    blit drawFrom: beginPoint to: endPoint.
    ^self
