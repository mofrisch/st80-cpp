ArrayedCollection class>>with: firstObject with: secondObject with: thirdObject
    | result |
    result := self new: 3.
    result at: 1 put: firstObject.
    result at: 2 put: secondObject.
    result at: 3 put: thirdObject.
    ^result
