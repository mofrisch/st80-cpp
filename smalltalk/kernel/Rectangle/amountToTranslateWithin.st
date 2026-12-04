Rectangle>>amountToTranslateWithin: aRectangle
    | dx dy |
    dx := self translationFrom: self left to: self right within: aRectangle left until: aRectangle right.
    dy := self translationFrom: self top to: self bottom within: aRectangle top until: aRectangle bottom.
    ^Point x: dx y: dy
