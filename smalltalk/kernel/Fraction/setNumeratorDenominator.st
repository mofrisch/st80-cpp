Fraction>>setNumerator: top denominator: bottom
    ((top isKindOf: SmallInteger) not) ifTrue: [ ^self error: 'fraction numerator must be a SmallInteger' ].
    ((bottom isKindOf: SmallInteger) not) ifTrue: [ ^self error: 'fraction denominator must be a SmallInteger' ].
    (bottom = 0) ifTrue: [ ^self error: 'zero denominator' ].
    (bottom < 0) ifTrue: [ ^self setNumerator: top negated denominator: bottom negated ].
    numerator := top.
    denominator := bottom.
    ^self
