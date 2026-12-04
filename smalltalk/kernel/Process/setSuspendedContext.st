Process>>suspendedContext: aContext
    ((aContext isNil | (aContext isKindOf: ContextPart)) not) ifTrue: [ ^self error: 'Expected a context or nil' ].
    suspendedContext := aContext.
    ^self
