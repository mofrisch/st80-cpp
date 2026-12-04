Form>>setExtent: extentPoint fromArray: words setOffset: offsetPoint
    | index count |
    self extent: extentPoint offset: offsetPoint.
    index := 0.
    count := words size.
    [index < count] whileTrue: [
        index := index + 1.
        bits at: index put: (words at: index) ].
    ^self
