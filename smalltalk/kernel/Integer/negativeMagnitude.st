Integer>>negativeMagnitude
    "Use the negative range so the smallest SmallInteger needs no positive counterpart."
    (self < 0) ifTrue: [ ^self ].
    ^self negated
