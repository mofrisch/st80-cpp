BitBlt>>merge: source with: destination
    "The rule's low bit describes two black pixels, its high bit two white pixels."
    | shift |
    shift := (source * 2) + destination - 3.
    ^(combinationRule bitShift: shift) bitAnd: 1
