Cursor class>>extent: extentPoint fromArray: words offset: offsetPoint
    (extentPoint = (16 @ 16)) ifTrue: [ ^super extent: extentPoint fromArray: words offset: offsetPoint ].
    ^self error: 'cursors must be 16@16'
