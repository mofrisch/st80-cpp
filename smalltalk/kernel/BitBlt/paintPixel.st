BitBlt>>paintAt: target source: source mask: mask previous: previous
    (source = 0) ifTrue: [ ^destForm setPixel: previous at: target ].
    ^destForm setPixel: mask at: target
