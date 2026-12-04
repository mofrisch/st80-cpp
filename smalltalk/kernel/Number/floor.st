Number>>floor
    | integer |
    integer := self truncated.
    (self < integer) ifTrue: [ ^integer - 1 ].
    ^integer
