Line class>>from: beginPoint to: endPoint withForm: aForm
    | line |
    line := super new: 2.
    line add: beginPoint.
    line add: endPoint.
    line form: aForm.
    ^line
