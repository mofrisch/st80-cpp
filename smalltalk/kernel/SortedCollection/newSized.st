SortedCollection class>>new: capacity
    ^(super new: capacity) sortBlock: [ :left :right | left <= right ]
