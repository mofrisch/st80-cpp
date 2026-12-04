Point>>dotProduct: aPoint
    "The original protocol sums the magnitudes of the coordinate products."
    | product |
    product := self * aPoint.
    ^product x abs + product y abs
