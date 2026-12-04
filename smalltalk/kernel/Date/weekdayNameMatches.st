Date class>>weekdayName: name matches: query
    (name size ~= query size) ifTrue: [ ^false ].
    ^self monthName: name startsWith: query
