Rectangle>>insetBy: delta
    (delta isKindOf: Rectangle) ifTrue: [ ^self insetOriginBy: delta origin cornerBy: delta corner ].
    ^self insetOriginBy: delta cornerBy: delta
