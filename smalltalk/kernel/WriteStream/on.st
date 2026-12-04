WriteStream>>on: aCollection
    collection := aCollection.
    position := 0.
    readLimit := 0.
    writeLimit := aCollection size.
    ^self
