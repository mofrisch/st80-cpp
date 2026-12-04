LargePositiveInteger>>negated
    (self normalizedDigitLength = 0) ifTrue: [ ^self ].
    ((self digitCompare: SmallInteger minVal) = 0) ifTrue: [ ^SmallInteger minVal ].
    ^self copyto: (LargeNegativeInteger new: self digitLength)
