Time>>printTwoDigits: number on: stream
    (number < 10) ifTrue: [ ^self printLeadingZeroFor: number on: stream ].
    ^number printOn: stream
