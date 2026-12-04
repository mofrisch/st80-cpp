Date class>>daysBeforeYear: yearNumber
    | previous |
    previous := yearNumber - 1.
    ^(previous * 365) + (previous // 4) - (previous // 100) + (previous // 400)
