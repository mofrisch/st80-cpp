BitBlt>>copyRegion: target delta: delta
    (target width < 1) ifTrue: [ ^self ].
    (target height < 1) ifTrue: [ ^self ].
    (sourceForm == destForm) ifTrue: [
        ^self copyRegion: target delta: delta xStep: (self stepFor: delta x) yStep: (self stepFor: delta y) ].
    ^self copyRegion: target delta: delta xStep: 1 yStep: 1
