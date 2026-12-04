Object>>isKindOf: aClass
    | actual |
    actual := self class.
    (actual == aClass) ifTrue: [ ^true ].
    ^actual inheritsFrom: aClass
