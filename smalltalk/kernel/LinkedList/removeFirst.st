LinkedList>>removeFirst
    | removed |
    self emptyCheck.
    (firstLink == lastLink) ifTrue: [ ^self removeOnly ].
    removed := firstLink.
    firstLink := removed nextLink.
    removed nextLink: nil.
    ^removed
