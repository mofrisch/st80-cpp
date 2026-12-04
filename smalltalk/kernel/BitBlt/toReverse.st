BitBlt class>>toReverse: aRectangle
    ^self destForm: nil sourceForm: nil halftoneForm: nil combinationRule: Form reverse destOrigin: aRectangle origin sourceOrigin: (0 @ 0) extent: aRectangle extent clipRect: aRectangle
