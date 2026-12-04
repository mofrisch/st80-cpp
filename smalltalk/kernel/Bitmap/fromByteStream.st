Bitmap>>fromByteStream: aStream
    | index limit high low |
    index := 1.
    limit := self size.
    [ (index <= limit) ] whileTrue: [
        high := aStream next asInteger.
        low := aStream next asInteger.
        self at: index put: (high * 256 + low).
        index := index + 1 ].
    ^self
