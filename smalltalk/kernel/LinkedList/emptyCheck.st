LinkedList>>emptyCheck
    (self isEmpty) ifTrue: [ ^self error: 'This collection is empty' ].
    ^self
