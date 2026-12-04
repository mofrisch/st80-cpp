OpaqueForm>>valueAt: aPoint put: pixel
    shape valueAt: aPoint put: (1 - (pixel // 2)).
    figure valueAt: aPoint put: (pixel \\ 2).
    ^self
