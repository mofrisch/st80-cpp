Integer>>negativeGcd: anotherInteger
    | dividend divisor remainder |
    dividend := self negativeMagnitude.
    divisor := anotherInteger negativeMagnitude.
    [ true ] whileTrue: [
        (divisor = 0) ifTrue: [ ^dividend ].
        remainder := dividend \\ divisor.
        dividend := divisor.
        divisor := remainder ]
