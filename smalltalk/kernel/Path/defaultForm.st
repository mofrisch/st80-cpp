Path>>defaultForm
    | dot |
    dot := Form extent: (1 @ 1).
    dot valueAt: (0 @ 0) put: 1.
    ^dot
