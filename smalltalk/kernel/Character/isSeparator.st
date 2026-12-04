Character>>isSeparator
    | code |
    code := self asciiValue.
    (code = 32) ifTrue: [ ^true ].
    (code = 13) ifTrue: [ ^true ].
    (code = 9) ifTrue: [ ^true ].
    (code = 10) ifTrue: [ ^true ].
    ^code = 12
