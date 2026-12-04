LinkedList>>size
    | link count |
    link := firstLink.
    count := 0.
    [ link notNil ] whileTrue: [
        count := count + 1.
        link := link nextLink ].
    ^count
