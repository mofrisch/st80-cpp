Collection>>reject: predicate
    ^self select: [ :item | (predicate value: item) not ]
