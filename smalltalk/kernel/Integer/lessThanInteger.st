Integer>>lessThanInteger: other
    | left right comparison |
    left := self digitSign.
    right := other digitSign.
    (left ~= right) ifTrue: [ ^left < right ].
    comparison := self digitCompare: other.
    (left < 0) ifTrue: [ ^comparison > 0 ].
    ^comparison < 0
