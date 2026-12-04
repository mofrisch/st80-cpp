WriteStream>>growAndPut: item
    self grow.
    ^self nextPut: item
