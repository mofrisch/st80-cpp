InstructionStream class>>on: aMethod
    ^self new method: aMethod pc: aMethod initialPC
