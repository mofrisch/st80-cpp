OrderedCollection>>at: index put: item
    ^self basicAt: (self checkIndex: index) put: item
