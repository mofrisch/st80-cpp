Process class>>forContext: aContext priority: anInteger
    | process |
    process := self new.
    process suspendedContext: aContext.
    process priority: anInteger.
    ^process
