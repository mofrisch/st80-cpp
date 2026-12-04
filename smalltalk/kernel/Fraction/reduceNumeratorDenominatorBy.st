Fraction class>>reduceNumerator: top denominator: bottom by: divisor
    | reducedTop reducedBottom |
    reducedTop := top quo: divisor.
    reducedBottom := bottom quo: divisor.
    (reducedBottom = 1) ifTrue: [ ^reducedTop ].
    ^self numerator: reducedTop denominator: reducedBottom
