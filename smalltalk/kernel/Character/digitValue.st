Character>>digitValue
    | code |
    code := self asciiValue.
    (self isDigit) ifTrue: [ ^code - 48 ].
    (self isUppercase) ifTrue: [ ^code - 55 ].
    ^-1
