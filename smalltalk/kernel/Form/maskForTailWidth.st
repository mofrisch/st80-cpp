Form>>maskForTailWidth: tailWidth
    (tailWidth = 0) ifTrue: [ ^65535 ].
    ^(65535 bitShift: (16 - tailWidth)) bitAnd: 65535
