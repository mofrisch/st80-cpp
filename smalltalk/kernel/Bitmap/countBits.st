Bitmap>>countBits
    | count index limit |
    count := 0.
    index := 1.
    limit := self size.
    [ (index <= limit) ] whileTrue: [
        count := count + (self countBitsInWord: (self at: index)).
        index := index + 1 ].
    ^count
