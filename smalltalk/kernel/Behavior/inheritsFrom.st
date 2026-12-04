Behavior>>inheritsFrom: aClass
    | current |
    current := self superclass.
    [ true ] whileTrue: [
        (current == nil) ifTrue: [ ^false ].
        (current == aClass) ifTrue: [ ^true ].
        current := current superclass ]
