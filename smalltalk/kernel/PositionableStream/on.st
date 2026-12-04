PositionableStream>>on: aCollection
    collection := aCollection.
    position := 0.
    readLimit := aCollection size.
    ^self
