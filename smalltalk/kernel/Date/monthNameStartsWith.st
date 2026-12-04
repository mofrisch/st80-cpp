Date class>>monthName: name startsWith: prefix
    | index limit first second |
    limit := prefix size.
    (limit = 0) ifTrue: [ ^false ].
    (limit > name size) ifTrue: [ ^false ].
    index := 1.
    [ true ] whileTrue: [
        (index > limit) ifTrue: [ ^true ].
        first := (name at: index) asLowercase.
        second := (prefix at: index) asLowercase.
        (first ~= second) ifTrue: [ ^false ].
        index := index + 1 ]
