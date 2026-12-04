LinkedList>>checkLink: aLink
    ((aLink isKindOf: Link) not) ifTrue: [ ^self error: 'Expected a Link' ].
    (aLink == lastLink) ifTrue: [ ^self error: 'The link is already in the list' ].
    (aLink nextLink notNil) ifTrue: [ ^self error: 'The link already has a successor' ].
    ^self
