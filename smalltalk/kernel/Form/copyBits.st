Form>>copyBits: sourceRect from: source at: destinationPoint clippingBox: clip rule: rule mask: halftone
    | blit |
    blit := BitBlt destForm: self sourceForm: source halftoneForm: halftone combinationRule: rule destOrigin: destinationPoint sourceOrigin: sourceRect origin extent: sourceRect extent clipRect: clip.
    blit copyBits.
    ^self
