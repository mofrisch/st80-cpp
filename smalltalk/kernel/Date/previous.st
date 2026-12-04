Date>>previous: dayName
    ^self subtractDays: (self weekdayIndex - (Date dayOfWeek: dayName)) \\ 7
