Fraction>>< aNumber
    | other leftTop leftBottom rightTop rightBottom leftQuotient rightQuotient leftRemainder rightRemainder |
    (aNumber isKindOf: Integer) ifTrue: [ ^self lessThanInteger: aNumber ].
    other := self coerce: aNumber.
    leftTop := numerator.
    leftBottom := denominator.
    rightTop := other numerator.
    rightBottom := other denominator.
    [ true ] whileTrue: [
        leftQuotient := leftTop // leftBottom.
        rightQuotient := rightTop // rightBottom.
        (leftQuotient < rightQuotient) ifTrue: [ ^true ].
        (rightQuotient < leftQuotient) ifTrue: [ ^false ].
        leftRemainder := leftTop \\ leftBottom.
        rightRemainder := rightTop \\ rightBottom.
        (rightRemainder = 0) ifTrue: [ ^false ].
        (leftRemainder = 0) ifTrue: [ ^true ].
        leftTop := rightBottom.
        rightTop := leftBottom.
        leftBottom := rightRemainder.
        rightBottom := leftRemainder ]
