Integer>>factorial
    | factor product |
    (self < 0) ifTrue: [ ^self error: 'factorial requires a nonnegative integer' ].
    factor := self.
    product := 1.
    [ true ] whileTrue: [
        (factor < 2) ifTrue: [ ^product ].
        product := product * factor.
        factor := factor - 1 ]
