nil subclass: #Object.

Object subclass: #Behavior.
Behavior subclass: #ClassDescription.
ClassDescription subclass: #Class.
ClassDescription subclass: #Metaclass.

Object subclass: #Magnitude.
Magnitude subclass: #Character instanceVariableNames: 'value'.
Magnitude subclass: #Date instanceVariableNames: 'day year'.
Magnitude subclass: #Time instanceVariableNames: 'hours minutes seconds'.
Magnitude subclass: #Number.
Number subclass: #Float.
Number subclass: #Fraction instanceVariableNames: 'numerator denominator'.
Number subclass: #Integer.
Integer variableByteSubclass: #LargeNegativeInteger.
Integer variableByteSubclass: #LargePositiveInteger.
Integer subclass: #SmallInteger.
Magnitude subclass: #LookupKey instanceVariableNames: 'key'.
LookupKey subclass: #Association instanceVariableNames: 'value'.

Object subclass: #Link instanceVariableNames: 'nextLink'.
Link subclass: #Process instanceVariableNames: 'suspendedContext priority myList'.
Object subclass: #ProcessorScheduler.
Object subclass: #Delay.
Object subclass: #SharedQueue.

Object subclass: #Collection.
Collection subclass: #SequenceableCollection.
SequenceableCollection subclass: #LinkedList instanceVariableNames: 'firstLink lastLink'.
LinkedList subclass: #Semaphore instanceVariableNames: 'excessSignals'.
SequenceableCollection subclass: #ArrayedCollection.
ArrayedCollection variableSubclass: #Array.
ArrayedCollection variableWordSubclass: #Bitmap.
Bitmap subclass: #DisplayBitmap.
ArrayedCollection subclass: #RunArray instanceVariableNames: 'runs values'.
ArrayedCollection variableByteSubclass: #String.
String subclass: #Symbol.
ArrayedCollection subclass: #Text instanceVariableNames: 'string runs'.
ArrayedCollection variableByteSubclass: #ByteArray.
ByteArray subclass: #CompiledMethod.
SequenceableCollection subclass: #Interval instanceVariableNames: 'start stop step'.
SequenceableCollection variableSubclass: #OrderedCollection instanceVariableNames: 'firstIndex lastIndex'.
OrderedCollection variableSubclass: #SortedCollection instanceVariableNames: 'sortBlock'.
Collection subclass: #Bag instanceVariableNames: 'contents'.
Collection subclass: #MappedCollection instanceVariableNames: 'domain map'.
Collection variableSubclass: #Set instanceVariableNames: 'tally'.
Set subclass: #Dictionary.
Dictionary subclass: #IdentityDictionary.
IdentityDictionary subclass: #MethodDictionary.
Dictionary subclass: #SystemDictionary.

Object subclass: #Stream.
Stream subclass: #PositionableStream instanceVariableNames: 'collection position readLimit'.
PositionableStream subclass: #ReadStream.
PositionableStream subclass: #WriteStream instanceVariableNames: 'writeLimit'.
WriteStream subclass: #ReadWriteStream.
ReadWriteStream subclass: #ExternalStream.
ExternalStream subclass: #FileStream.
Stream subclass: #Random instanceVariableNames: 'seed'.
Object subclass: #File.
Object subclass: #FileDirectory.
Object subclass: #FilePage.

Object subclass: #Boolean.
Boolean subclass: #False.
Boolean subclass: #True.
Object subclass: #UndefinedObject.

Object subclass: #InstructionStream instanceVariableNames: 'sender pc'.
InstructionStream subclass: #ContextPart instanceVariableNames: 'stackp'.
ContextPart variableSubclass: #MethodContext instanceVariableNames: 'method receiverMap receiver'.
ContextPart variableSubclass: #BlockContext instanceVariableNames: 'nargs startpc home'.
Object subclass: #Message instanceVariableNames: 'selector args'.

Object subclass: #Point instanceVariableNames: 'x y'.
Object subclass: #Rectangle instanceVariableNames: 'origin corner'.
Object subclass: #BitBlt instanceVariableNames: 'destForm sourceForm halftoneForm combinationRule destX destY width height sourceX sourceY clipX clipY clipWidth clipHeight'.
BitBlt subclass: #CharacterScanner.
BitBlt subclass: #Pen.
Object subclass: #DisplayObject.
DisplayObject subclass: #DisplayMedium.
DisplayMedium subclass: #Form instanceVariableNames: 'bits width height offset'.
Form subclass: #Cursor.
Form subclass: #DisplayScreen.
DisplayObject subclass: #InfiniteForm instanceVariableNames: 'patternForm'.
DisplayObject subclass: #OpaqueForm instanceVariableNames: 'figure shape'.
DisplayObject subclass: #Path instanceVariableNames: 'form collectionOfPoints'.
Path subclass: #Arc instanceVariableNames: 'quadrant radius center'.
Arc subclass: #Circle.
Path subclass: #Curve.
Path subclass: #Line.
Path subclass: #LinearFit.
Path subclass: #Spline.

Stream subclass: #TerminalInput.
WriteStream subclass: #TerminalOutput.
Object subclass: #InvalidExpression.
Object subclass: #EvaluationError instanceVariableNames: 'message'.
WriteStream subclass: #ByteWriteBuffer.
