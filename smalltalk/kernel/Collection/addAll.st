Collection>>addAll: items
    items do: [ :item | self add: item ].
    ^items
