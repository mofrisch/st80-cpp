BitBlt>>copyBits
    | destination source extentPoint clip target delta |
    ((combinationRule < 0) | (combinationRule > 16)) ifTrue: [ ^self error: 'Invalid BitBlt rule' ].
    destination := Point x: destX truncated y: destY truncated.
    source := Point x: sourceX truncated y: sourceY truncated.
    extentPoint := Point x: width truncated y: height truncated.
    clip := Rectangle origin: (clipX truncated @ clipY truncated) extent: (clipWidth truncated @ clipHeight truncated).
    target := Rectangle origin: destination extent: extentPoint.
    target := (target intersect: clip) intersect: destForm boundingBox.
    delta := source - destination.
    (sourceForm == nil) ifTrue: [ ^self copyRegion: target delta: delta ].
    target := target intersect: (sourceForm boundingBox translateBy: ((0 @ 0) - delta)).
    ^self copyRegion: target delta: delta
