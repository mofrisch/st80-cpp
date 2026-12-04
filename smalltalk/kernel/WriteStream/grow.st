WriteStream>>grow
    | replacement index item |
    writeLimit := writeLimit * 2 + 1.
    replacement := collection class new: writeLimit.
    index := 1.
    [ (index <= readLimit) ] whileTrue: [
        item := collection at: index.
        replacement at: index put: item.
        index := index + 1 ].
    collection := replacement.
    ^self
