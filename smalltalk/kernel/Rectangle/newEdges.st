Rectangle class>>left: leftNumber right: rightNumber top: topNumber bottom: bottomNumber
    | originPoint cornerPoint |
    originPoint := Point x: leftNumber y: topNumber.
    cornerPoint := Point x: rightNumber y: bottomNumber.
    ^self origin: originPoint corner: cornerPoint
