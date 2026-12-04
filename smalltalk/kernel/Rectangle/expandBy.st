Rectangle>>expandBy: delta
    (delta isKindOf: Rectangle) ifTrue: [ ^self expandOriginBy: delta origin cornerBy: delta corner ].
    ^self expandOriginBy: delta cornerBy: delta
