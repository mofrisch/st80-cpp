Rectangle>>translationFrom: start to: end within: lowerBound until: upperBound
    (end > upperBound) ifTrue: [ ^upperBound - end ].
    (start < lowerBound) ifTrue: [ ^lowerBound - start ].
    ^0
