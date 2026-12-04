Rectangle>>stripsOutside: overlap
    "The side strips span only the overlapping rows, so the four strips are disjoint."
    | strips |
    strips := OrderedCollection new: 4.
    self addStripTo: strips left: self left right: self right top: self top bottom: overlap top.
    self addStripTo: strips left: self left right: self right top: overlap bottom bottom: self bottom.
    self addStripTo: strips left: self left right: overlap left top: overlap top bottom: overlap bottom.
    self addStripTo: strips left: overlap right right: self right top: overlap top bottom: overlap bottom.
    ^strips
