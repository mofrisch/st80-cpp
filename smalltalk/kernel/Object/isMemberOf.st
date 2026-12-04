Object>>isMemberOf: aClass
    | actual |
    actual := self class.
    ^actual == aClass
