BitBlt>>setDestForm: destination sourceForm: source halftoneForm: halftone combinationRule: rule destOrigin: destinationPoint sourceOrigin: sourcePoint extent: extentPoint clipRect: clippingRectangle
    destForm := destination.
    sourceForm := source.
    halftoneForm := halftone.
    combinationRule := rule.
    self destOrigin: destinationPoint.
    self sourceOrigin: sourcePoint.
    width := extentPoint x.
    height := extentPoint y.
    ^self clipRect: clippingRectangle
