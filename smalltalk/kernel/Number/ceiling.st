Number>>ceiling
    | integer |
    integer := self truncated.
    (integer < self) ifTrue: [ ^integer + 1 ].
    ^integer
