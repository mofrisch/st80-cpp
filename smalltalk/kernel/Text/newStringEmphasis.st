Text class>>string: aString emphasis: code
    ^self string: aString runs: (RunArray new: aString size withAll: code)
