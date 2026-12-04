Path>>translatedBy: delta scaledBy: factor
    | count result index vertex |
    count := self size.
    result := Path new: count.
    result form: self form.
    index := 0.
    [index < count] whileTrue: [
        index := index + 1.
        vertex := self at: index.
        vertex := (vertex scaleBy: factor) translateBy: delta.
        result add: (Point x: vertex x truncated y: vertex y truncated) ].
    ^result
