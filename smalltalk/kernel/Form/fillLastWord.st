Form>>fillLastWord: index with: word tailMask: tailMask
    "A fill changes visible pixels and leaves the padding bits alone."
    | previous visible padding |
    previous := bits at: index.
    visible := word bitAnd: tailMask.
    padding := previous bitAnd: tailMask bitInvert.
    ^bits at: index put: (visible bitOr: padding)
