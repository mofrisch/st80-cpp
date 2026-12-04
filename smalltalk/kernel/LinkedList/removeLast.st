LinkedList>>removeLast
    | removed previous |
    self emptyCheck.
    (firstLink == lastLink) ifTrue: [ ^self removeOnly ].
    removed := lastLink.
    previous := firstLink.
    [ (previous nextLink == removed) not ] whileTrue: [
        previous := previous nextLink ].
    previous nextLink: nil.
    lastLink := previous.
    ^removed
