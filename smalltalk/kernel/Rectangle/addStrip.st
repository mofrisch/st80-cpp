Rectangle>>addStripTo: strips left: leftEdge right: rightEdge top: topEdge bottom: bottomEdge
    ((leftEdge < rightEdge) & (topEdge < bottomEdge)) ifTrue: [
        ^strips add: (Rectangle left: leftEdge right: rightEdge top: topEdge bottom: bottomEdge) ].
    ^self
