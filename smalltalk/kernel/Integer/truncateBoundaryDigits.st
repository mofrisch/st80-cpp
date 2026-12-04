Integer>>truncateBoundaryDigits
    ((self negative) not) ifTrue: [ ^self ].
    ((self digitCompare: SmallInteger minVal) = 0) ifTrue: [ ^SmallInteger minVal ].
    ^self
