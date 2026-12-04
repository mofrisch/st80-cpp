Date class>>daysInYear: yearNumber
    ^365 + (self leapYear: yearNumber)
