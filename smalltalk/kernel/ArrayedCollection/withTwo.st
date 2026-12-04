ArrayedCollection class>>with: firstObject with: secondObject
    | result |
    result := self new: 2.
    result at: 1 put: firstObject.
    result at: 2 put: secondObject.
    ^result
