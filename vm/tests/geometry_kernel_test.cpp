#include "bootstrap.hpp"
#include "interpreter_test_support.hpp"
#include "test_runner.hpp"

#include <array>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace {

using st80::Heap;
using st80::Oop;

Oop send(Heap& heap, Oop receiver, std::string_view selector,
         std::initializer_list<Oop> arguments = {}) {
    std::vector<Oop> literals{receiver};
    literals.insert(literals.end(), arguments.begin(), arguments.end());
    const auto selectorIndex = literals.size();
    literals.push_back(heap.internSymbol(selector));

    std::vector<std::byte> code;
    for (std::size_t slot = 0; slot < selectorIndex; ++slot) {
        code.push_back(st80::test::literalAt(slot));
    }
    code.push_back(static_cast<std::byte>(st80::Opcode::extendedSend));
    code.push_back(static_cast<std::byte>((arguments.size() << 5) | selectorIndex));
    code.push_back(st80::test::returnTop);
    return st80::executeMethod(heap, heap.newCompiledMethod({}, literals, code));
}

void expect(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

Oop point(Heap& heap, std::size_t x, std::size_t y) {
    return send(heap, heap.findClass("Point").value(), "x:y:",
                {heap.newSmallIntegerFromSize(x), heap.newSmallIntegerFromSize(y)});
}

void expectPoint(Heap& heap, Oop object, std::int64_t x, std::int64_t y, const char* message) {
    expect(heap.classOf(object) == heap.findClass("Point").value() &&
           heap.smallIntegerValue(send(heap, object, "x")) == x &&
           heap.smallIntegerValue(send(heap, object, "y")) == y, message);
}

void pointProtocolUsesBothCoordinates() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto two = heap.newSmallIntegerFromSize(2);
    const auto three = heap.newSmallIntegerFromSize(3);
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto aPoint = send(heap, two, "@", {three});
    expect(send(heap, aPoint, "x") == two && send(heap, aPoint, "y") == three,
           "Number>>@ must preserve both coordinate Oops");
    expectPoint(heap, send(heap, aPoint, "+", {two}), 4, 5,
                "Point addition must coerce a scalar to both coordinates");
    expectPoint(heap, send(heap, aPoint, "-", {point(heap, 1, 4)}), 1, -1,
                "Point subtraction must use the corresponding coordinates");
    expectPoint(heap, send(heap, aPoint, "transpose"), 3, 2,
                "Point transpose must exchange x and y");
    const auto another = point(heap, 2, 3);
    expect(aPoint != another && send(heap, aPoint, "=", {another}) == objects.trueObject &&
           send(heap, aPoint, "=", {two}) == objects.falseObject,
           "Point equality must compare coordinates of points of the same species");
    expect(send(heap, aPoint, "<", {point(heap, 4, 2)}) == objects.falseObject &&
           send(heap, aPoint, "<", {point(heap, 4, 5)}) == objects.trueObject,
           "Point comparisons must compare both axes");
    expect(heap.stringValue(send(heap, aPoint, "printString")) == "2@3",
           "A point must print both coordinates in Smalltalk notation");
    expectPoint(heap, send(heap, aPoint, "grid:", {point(heap, 0, 2)}), 0, 4,
                "A zero grid coordinate projects that axis to zero");
    expectPoint(heap, send(heap, send(heap, aPoint, "/", {two}), "rounded"), 1, 2,
                "Rounding a quotient must round each coordinate");
    expect(send(heap, aPoint, "x:", {one}) == aPoint && send(heap, aPoint, "x") == one &&
           send(heap, aPoint, "y") == three && send(heap, another, "x") != one,
           "Changing a coordinate must only update that slot of the receiver");
}

void rectangleProtocolDistinguishesContainmentAndOverlap() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto four = heap.newSmallIntegerFromSize(4);
    const auto two = heap.newSmallIntegerFromSize(2);
    const auto rectangleClass = heap.findClass("Rectangle").value();
    const auto origin = point(heap, 1, 1);
    const auto rectangle = send(heap, origin, "extent:", {point(heap, 4, 4)});
    expect(send(heap, rectangle, "origin") == origin,
           "An extent constructor must keep the original origin");
    expectPoint(heap, send(heap, rectangle, "corner"), 5, 5, "Extent must be relative to the origin");
    expectPoint(heap, send(heap, rectangle, "center"), 3, 3, "Center must average both corners");
    expect(heap.smallIntegerValue(send(heap, rectangle, "area")) == 16,
           "Area must be the product of width and height");
    expect(send(heap, rectangle, "containsPoint:", {origin}) == objects.trueObject &&
           send(heap, rectangle, "containsPoint:", {point(heap, 5, 2)}) == objects.falseObject &&
           send(heap, rectangle, "containsPoint:", {point(heap, 2, 5)}) == objects.falseObject,
           "Containment must include the upper-left edges and exclude the lower-right edges");
    expect(send(heap, rectangle, "contains:", {rectangle}) == objects.trueObject,
           "Rectangle containment must include equal bounds");
    const auto other = send(heap, rectangleClass, "left:right:top:bottom:",
                            {four, heap.newSmallIntegerFromSize(8), two, heap.newSmallIntegerFromSize(6)});
    expect(send(heap, rectangle, "intersects:", {other}) == objects.trueObject,
           "Intersecting rectangles must share positive area");
    const auto touching = send(heap, point(heap, 5, 2), "corner:", {point(heap, 8, 6)});
    expect(send(heap, rectangle, "intersects:", {touching}) == objects.falseObject,
           "Rectangles sharing only an edge must not intersect");
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto central = send(heap, point(heap, 2, 2), "corner:", {point(heap, 4, 4)});
    const auto strips = send(heap, rectangle, "areasOutside:", {central});
    expect(heap.smallIntegerValue(send(heap, strips, "size")) == 4,
           "Subtracting an internal rectangle must leave four disjoint strips");
    std::int64_t remainingArea = 0;
    for (std::size_t i = 1; i <= 4; ++i) {
        const auto strip = send(heap, strips, "at:", {heap.newSmallIntegerFromSize(i)});
        expect(send(heap, strip, "intersects:", {central}) == objects.falseObject,
               "Each strip must exclude the removed area");
        remainingArea += heap.smallIntegerValue(send(heap, strip, "area"));
    }
    expect(remainingArea == 12 && send(heap, send(heap, rectangle, "areasOutside:", {touching}), "at:", {one}) == rectangle,
           "Subtracting a rectangle must conserve the remaining area and retain a disjoint receiver");
    const auto overlap = send(heap, rectangle, "intersect:", {other});
    expectPoint(heap, send(heap, overlap, "origin"), 4, 2, "Intersection must use the larger coordinates");
    expectPoint(heap, send(heap, overlap, "corner"), 5, 5, "Intersection must use the smaller coordinates");
    const auto unionBounds = send(heap, rectangle, "merge:", {other});
    expectPoint(heap, send(heap, unionBounds, "corner"), 8, 6, "Merge must bound both rectangles");
    const auto inset = send(heap, rectangle, "insetBy:", {heap.newSmallIntegerFromSize(1)});
    expectPoint(heap, send(heap, inset, "origin"), 2, 2, "Scalar insets must move both coordinates inward");
    expectPoint(heap, send(heap, inset, "corner"), 4, 4, "Scalar insets must shrink the far corner");
    const auto margins = send(heap, point(heap, 1, 2), "corner:", {point(heap, 3, 4)});
    const auto expanded = send(heap, rectangle, "expandBy:", {margins});
    expectPoint(heap, send(heap, expanded, "origin"), 0, -1, "Expansion must use the origin margin");
    expectPoint(heap, send(heap, expanded, "corner"), 8, 9, "Expansion must use the corner margin");
    expectPoint(heap, send(heap, other, "amountToTranslateWithin:", {rectangle}), -3, -1,
                "Translation bounds must keep the right and bottom edges within the target");
    const auto copy = send(heap, rectangle, "copy");
    expect(copy != rectangle && send(heap, copy, "=", {rectangle}) == objects.trueObject &&
           send(heap, rectangle, "=", {origin}) == objects.falseObject,
           "Rectangle equality must compare both corners of rectangles of the same species");
    expect(send(heap, rectangle, "width:", {two}) == rectangle &&
           heap.smallIntegerValue(send(heap, rectangle, "width")) == 2 &&
           heap.smallIntegerValue(send(heap, copy, "width")) == 4,
           "A copied rectangle must own independent corners");
    expect(heap.stringValue(send(heap, copy, "printString")) == "1@1 corner: 5@5",
           "A rectangle must print clearly which corners it stores");
}

void linkAndAssociationStoreTheirOwnFields() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto linkClass = heap.findClass("Link").value();
    const auto tail = send(heap, linkClass, "new");
    expect(send(heap, tail, "nextLink") == objects.nilObject,
           "A newly allocated Link must terminate in nil");
    const auto head = send(heap, linkClass, "nextLink:", {tail});
    expect(heap.classOf(head) == linkClass && head != tail && send(heap, head, "nextLink") == tail,
           "Link class>>nextLink: must allocate a link referring to the argument");
    expect(send(heap, head, "nextLink:", {objects.nilObject}) == objects.nilObject &&
           send(heap, head, "nextLink") == objects.nilObject,
           "Link>>nextLink: must update the reference and answer the argument");

    const auto key = heap.newSmallIntegerFromSize(7);
    const auto value = heap.newSmallIntegerFromSize(20);
    const auto associationClass = heap.findClass("Association").value();
    const auto association = send(heap, associationClass, "key:value:", {key, value});
    const auto otherAssociation = send(heap, associationClass, "key:value:", {key, objects.nilObject});
    const auto lookupKey = send(heap, heap.findClass("LookupKey").value(), "key:", {key});
    expect(send(heap, association, "key") == key && send(heap, association, "value") == value &&
           send(heap, lookupKey, "key") == key,
           "Association must store its value after the inherited key slot");
    expect(send(heap, association, "=", {otherAssociation}) == objects.trueObject &&
           send(heap, association, "=", {lookupKey}) == objects.falseObject,
           "LookupKey equality must compare species and key independently of the associated value");
    expect(send(heap, association, "hash") == send(heap, key, "hash"),
           "An association must inherit its key's hash");
    expect(send(heap, otherAssociation, "value:", {key}) == otherAssociation &&
           send(heap, otherAssociation, "value") == key && send(heap, association, "value") == value,
           "Updating one association must preserve another association with the same key");
}

void messagesConstructIndexedArgumentArrays() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto messageClass = heap.findClass("Message").value();
    const auto arrayClass = heap.findClass("Array").value();
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto selector = heap.internSymbol("at:");
    const auto unary = send(heap, messageClass, "selector:", {objects.yourselfSelector});
    const auto unaryArguments = send(heap, unary, "arguments");
    expect(send(heap, unary, "selector") == objects.yourselfSelector && heap.classOf(unaryArguments) == arrayClass &&
           heap.smallIntegerValue(send(heap, unaryArguments, "size")) == 0,
           "A unary message must retain its selector and an empty Array");
    const auto single = send(heap, messageClass, "selector:argument:", {selector, objects.falseObject});
    const auto singleArguments = send(heap, single, "arguments");
    expect(send(heap, single, "selector") == selector && heap.classOf(singleArguments) == arrayClass &&
           heap.smallIntegerValue(send(heap, singleArguments, "size")) == 1 &&
           send(heap, singleArguments, "at:", {one}) == objects.falseObject,
           "A one-argument message must retain its argument in the first array slot");
    const auto explicitArguments = send(heap, messageClass, "selector:arguments:", {selector, singleArguments});
    expect(send(heap, explicitArguments, "arguments") == singleArguments,
           "Message must preserve the identity of an explicitly supplied Array");
    const auto printable = send(heap, messageClass, "selector:argument:", {selector, one});
    expect(heap.stringValue(send(heap, printable, "printString")) == "a Message with selector: at: and arguments: (1 )",
           "A message must print its selector and the contents of its argument array");
}

void formsStoreAndCopyWordAlignedPixels() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto formClass = heap.findClass("Form").value();
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto zero = heap.newSmallIntegerFromSize(0);
    const auto extent = point(heap, 17, 2);
    const auto lastFirstRow = point(heap, 16, 0);
    const auto firstSecondRow = point(heap, 0, 1);
    const auto outside = point(heap, 17, 0);
    const auto form = send(heap, formClass, "extent:", {extent});
    const auto bits = send(heap, form, "bits");
    expect(heap.classOf(bits) == heap.findClass("Bitmap").value() &&
           heap.smallIntegerValue(send(heap, form, "size")) == 4 &&
           send(heap, form, "isAllWhite") == objects.trueObject,
           "A blank form must own zero-initialized words padded to a word boundary per row");
    expectPoint(heap, send(heap, form, "extent"), 17, 2, "Form extent must be independent of word padding");
    send(heap, form, "valueAt:put:", {lastFirstRow, one});
    send(heap, form, "valueAt:put:", {firstSecondRow, one});
    send(heap, form, "valueAt:put:", {outside, one});
    expect(heap.smallIntegerValue(send(heap, bits, "at:", {one})) == 0 &&
           heap.smallIntegerValue(send(heap, bits, "at:", {heap.newSmallIntegerFromSize(2)})) == 0x8000 &&
           heap.smallIntegerValue(send(heap, bits, "at:", {heap.newSmallIntegerFromSize(3)})) == 0x8000 &&
           heap.smallIntegerValue(send(heap, form, "valueAt:", {outside})) == 0,
           "Pixel writes must set the high bit first and clip outside the extent");
    expect(send(heap, form, "isAllWhite") == objects.falseObject,
           "A non-zero bitmap word must make the form non-blank");
    const auto copy = send(heap, form, "deepCopy");
    send(heap, form, "valueAt:put:", {lastFirstRow, zero});
    expect(send(heap, copy, "bits") != bits &&
           heap.smallIntegerValue(send(heap, copy, "valueAt:", {lastFirstRow})) == 1 &&
           heap.smallIntegerValue(send(heap, form, "valueAt:", {lastFirstRow})) == 0 &&
           heap.smallIntegerValue(send(heap, form, "valueAt:", {firstSecondRow})) == 1,
           "Clearing one copied form must preserve other pixels and the independent bitmap");
    const auto location = point(heap, 5, 6);
    send(heap, form, "offset:", {location});
    const auto box = send(heap, form, "relativeRectangle");
    expect(send(heap, box, "origin") == location,
           "A display object's relative rectangle must use its own offset");
    expectPoint(heap, send(heap, box, "corner"), 22, 8, "Form placement must preserve its extent");
    send(heap, form, "black");
    expect(heap.smallIntegerValue(send(heap, bits, "at:", {one})) == 0xFFFF &&
           heap.smallIntegerValue(send(heap, bits, "at:", {heap.newSmallIntegerFromSize(2)})) == 0x8000,
           "Filling a form must leave undisplayed padding bits alone");
    send(heap, form, "white");
    expect(send(heap, form, "isAllWhite") == objects.trueObject,
           "A filled form must become white when cleared");
}

void cursorsAndOpaqueFormsReuseFormStorage() {
    Heap heap;
    static_cast<void>(st80::bootstrap(heap));
    const auto cursorClass = heap.findClass("Cursor").value();
    const auto cursor = send(heap, cursorClass, "new");
    expect(heap.classOf(cursor) == cursorClass && heap.smallIntegerValue(send(heap, cursor, "size")) == 16,
           "Cursor class>>new must build a 16-by-16 bitmap for the subclass");
    expectPoint(heap, send(heap, cursor, "extent"), 16, 16, "Cursor size must match its Blue Book bitmap");
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto two = heap.newSmallIntegerFromSize(2);
    const auto formClass = heap.findClass("Form").value();
    const auto arrayClass = heap.findClass("Array").value();
    const auto word = heap.newSmallIntegerFromSize(0x8000);
    const auto words = send(heap, arrayClass, "with:", {word});
    const auto extent = point(heap, 1, 1);
    const auto origin = point(heap, 0, 0);
    const auto figure = send(heap, formClass, "extent:fromArray:offset:", {extent, words, origin});
    const auto shape = send(heap, formClass, "extent:", {extent});
    const auto opaque = send(heap, heap.findClass("OpaqueForm").value(), "figure:shape:", {figure, shape});
    expect(send(heap, opaque, "figure") == figure && send(heap, opaque, "shape") == shape &&
           heap.smallIntegerValue(send(heap, opaque, "valueAt:", {origin})) == 3,
           "The shape's transparent pixel must add two to the figure's black value");
    send(heap, opaque, "valueAt:put:", {origin, one});
    expect(heap.smallIntegerValue(send(heap, opaque, "valueAt:", {origin})) == 1 &&
           heap.smallIntegerValue(send(heap, shape, "valueAt:", {origin})) == 1,
           "Setting an opaque black pixel must update both the shape and the figure");
    send(heap, opaque, "valueAt:put:", {origin, two});
    expect(heap.smallIntegerValue(send(heap, opaque, "valueAt:", {origin})) == 2,
           "Setting transparency must clear the shape bit");
}

void pathsAndCirclesComputeGeometryInSmalltalk() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto lineClass = heap.findClass("Line").value();
    const auto begin = point(heap, 2, 3);
    const auto end = point(heap, 7, 1);
    const auto line = send(heap, lineClass, "from:to:withForm:", {begin, end, objects.nilObject});
    expect(heap.classOf(line) == lineClass && send(heap, line, "beginPoint") == begin &&
           send(heap, line, "endPoint") == end,
           "A Line must allocate its path on the subclass and store both endpoints");
    const auto bounds = send(heap, line, "boundingBox");
    expectPoint(heap, send(heap, bounds, "origin"), 2, 1, "Path bounds must use the minimum on each axis");
    expectPoint(heap, send(heap, bounds, "corner"), 7, 3, "Path bounds must use the maximum on each axis");
    const auto replacement = point(heap, 6, 8);
    expect(send(heap, line, "endPoint:", {replacement}) == replacement &&
           send(heap, line, "endPoint") == replacement,
           "A line endpoint setter must store and return its argument");
    const auto translated = send(heap, line, "translateBy:", {point(heap, 2, 1)});
    expect(heap.classOf(translated) == heap.findClass("Path").value() && send(heap, line, "beginPoint") == begin,
           "Path translation must create an independent path");
    expectPoint(heap, send(heap, translated, "firstPoint"), 4, 4, "Path translation must move the first point");
    expectPoint(heap, send(heap, translated, "secondPoint"), 8, 9, "Path translation must move every point");

    const auto circle = send(heap, heap.findClass("Circle").value(), "new");
    const auto center = point(heap, 6, 8);
    const auto radius = heap.newSmallIntegerFromSize(3);
    const auto quadrant = heap.newSmallIntegerFromSize(2);
    send(heap, circle, "center:radius:quadrant:", {center, radius, quadrant});
    expect(send(heap, circle, "center") == center && send(heap, circle, "radius") == radius &&
           send(heap, circle, "quadrant") == quadrant,
           "Circle must inherit the Arc coordinate and quadrant fields");
    const auto circleBounds = send(heap, circle, "boundingBox");
    expectPoint(heap, send(heap, circleBounds, "origin"), 3, 5, "Circle bounds must start one radius from the center");
    expectPoint(heap, send(heap, circleBounds, "extent"), 7, 7,
                "Circle bounds must include both the diameter and its one-pixel default brush");
}

void bitBltAppliesEveryMonochromeRuleAndPaintsWithHalftones() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto formClass = heap.findClass("Form").value();
    const auto arrayClass = heap.findClass("Array").value();
    const auto origin = point(heap, 0, 0);
    const auto extent = point(heap, 4, 1);
    const auto makeForm = [&](std::size_t word) {
        const auto words = send(heap, arrayClass, "with:", {heap.newSmallIntegerFromSize(word)});
        return send(heap, formClass, "extent:fromArray:offset:", {extent, words, origin});
    };
    const auto source = makeForm(0x3000);
    const auto clip = send(heap, source, "boundingBox");
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto firstWord = [&](Oop form) {
        return heap.smallIntegerValue(send(heap, send(heap, form, "bits"), "at:", {one}));
    };
    for (std::size_t rule = 0; rule < 16; ++rule) {
        const auto destination = makeForm(0x5000);
        send(heap, destination, "copyBits:from:at:clippingBox:rule:mask:",
             {clip, source, origin, clip, heap.newSmallIntegerFromSize(rule), objects.nilObject});
        expect(firstWord(destination) == static_cast<std::int64_t>(rule << 12),
               "Each combination rule must preserve its four-entry pixel truth table");
    }

    const auto destination = makeForm(0xF000);
    const auto paintSource = makeForm(0xC000);
    const auto halftone = makeForm(0xA000);
    send(heap, destination, "copyBits:from:at:clippingBox:rule:mask:",
         {clip, paintSource, origin, clip, heap.newSmallIntegerFromSize(16), halftone});
    expect(firstWord(destination) == 0xB000,
           "Paint must preserve destination pixels outside the source and draw the halftone inside");
    const auto tileExtent = point(heap, 2, 1);
    const auto tileWords = send(heap, arrayClass, "with:", {heap.newSmallIntegerFromSize(0x8000)});
    const auto tile = send(heap, formClass, "extent:fromArray:offset:", {tileExtent, tileWords, origin});
    send(heap, destination, "fill:rule:mask:", {clip, heap.newSmallIntegerFromSize(3), tile});
    expect(firstWord(destination) == 0xA000, "A halftone must repeat across the destination");
}

void bitBltClipsAndCopiesOverlappingPixels() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto formClass = heap.findClass("Form").value();
    const auto arrayClass = heap.findClass("Array").value();
    const auto origin = point(heap, 0, 0);
    const auto one = heap.newSmallIntegerFromSize(1);
    const auto two = heap.newSmallIntegerFromSize(2);
    const auto three = heap.newSmallIntegerFromSize(3);
    const auto words = send(heap, arrayClass, "with:with:with:",
                           {heap.newSmallIntegerFromSize(0x9000), heap.newSmallIntegerFromSize(0x6000),
                            heap.newSmallIntegerFromSize(0x2000)});
    const auto extent = point(heap, 8, 3);
    const auto form = [&] { return send(heap, formClass, "extent:fromArray:offset:", {extent, words, origin}); };
    const auto at = [&](Oop aForm, Oop index) {
        return heap.smallIntegerValue(send(heap, send(heap, aForm, "bits"), "at:", {index}));
    };

    const auto sameRow = form();
    const auto row = send(heap, point(heap, 1, 0), "extent:", {point(heap, 5, 1)});
    send(heap, sameRow, "copy:from:in:rule:", {row, origin, sameRow, three});
    expect(at(sameRow, one) == 0xC800, "A horizontal self-copy must read source bits before overwriting them");

    const auto differentRows = form();
    const auto rows = send(heap, point(heap, 1, 1), "extent:", {point(heap, 5, 2)});
    send(heap, differentRows, "copy:from:in:rule:", {rows, origin, differentRows, three});
    expect(at(differentRows, one) == 0x9000 && at(differentRows, two) == 0x4800 && at(differentRows, three) == 0x3000,
           "A downward self-copy must start from the last row");

    const auto source = send(heap, formClass, "extent:", {point(heap, 4, 1)});
    send(heap, source, "black");
    const auto leftOfSource = send(heap, heap.findClass("Point").value(), "x:y:",
                                   {heap.newSmallInteger(objects.smallIntegerClass, -1), heap.newSmallIntegerFromSize(0)});
    const auto area = send(heap, leftOfSource, "extent:", {point(heap, 5, 1)});
    const auto destination = send(heap, formClass, "extent:", {point(heap, 5, 1)});
    const auto clip = send(heap, origin, "extent:", {point(heap, 3, 1)});
    send(heap, destination, "copyBits:from:at:clippingBox:rule:mask:",
         {area, source, origin, clip, three, objects.nilObject});
    expect(at(destination, one) == 0x6000, "A copy must clip to both its source and the destination clip rectangle");
}

void lineDisplayIsClippedAndIndependentOfEndpointOrder() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto lineClass = heap.findClass("Line").value();
    const auto formClass = heap.findClass("Form").value();
    const auto start = point(heap, 0, 0);
    const auto stop = point(heap, 4, 2);
    const auto forward = send(heap, lineClass, "from:to:withForm:", {start, stop, objects.nilObject});
    const auto reverse = send(heap, lineClass, "from:to:withForm:", {stop, start, objects.nilObject});
    const auto offset = point(heap, 1, 1);
    const auto clip = send(heap, point(heap, 2, 1), "extent:", {point(heap, 4, 2)});
    const auto size = point(heap, 8, 4);
    const auto first = send(heap, formClass, "extent:", {size});
    const auto second = send(heap, formClass, "extent:", {size});
    const auto over = heap.newSmallIntegerFromSize(3);
    send(heap, forward, "displayOn:at:clippingBox:rule:mask:", {first, offset, clip, over, objects.nilObject});
    send(heap, reverse, "displayOn:at:clippingBox:rule:mask:", {second, offset, clip, over, objects.nilObject});

    const auto firstBitmap = send(heap, first, "bits");
    const auto secondBitmap = send(heap, second, "bits");
    constexpr std::array expectedRows{0x0000, 0x2000, 0x1800, 0x0000};
    for (std::size_t row = 0; row < expectedRows.size(); ++row) {
        const auto index = heap.newSmallIntegerFromSize(row + 1);
        expect(heap.smallIntegerValue(send(heap, firstBitmap, "at:", {index})) == expectedRows[row] &&
               heap.smallIntegerValue(send(heap, secondBitmap, "at:", {index})) == expectedRows[row],
               "Reversing the endpoints must preserve the clipped Bresenham pixels");
    }
    expect(send(heap, forward, "beginPoint") == start && send(heap, forward, "endPoint") == stop,
           "Painting a line must preserve its reusable coordinates");
}

void lineDisplayUsesTheBrushOffsetAndStampsDegenerateLinesOnce() {
    Heap heap;
    const auto objects = st80::bootstrap(heap);
    const auto formClass = heap.findClass("Form").value();
    const auto brush = send(heap, formClass, "extent:", {point(heap, 2, 1)});
    send(heap, brush, "black");
    send(heap, brush, "offset:", {point(heap, 1, 0)});
    const auto destination = send(heap, formClass, "extent:", {point(heap, 8, 6)});
    const auto clip = send(heap, destination, "boundingBox");
    const auto bitmap = send(heap, destination, "bits");
    const auto over = heap.newSmallIntegerFromSize(3);
    send(heap, destination, "drawLine:from:to:clippingBox:rule:mask:",
         {brush, point(heap, 4, 1), point(heap, 2, 5), clip, over, objects.nilObject});

    constexpr std::array expectedRows{0x0000, 0x0600, 0x0600, 0x0C00, 0x0C00, 0x1800};
    for (std::size_t row = 0; row < expectedRows.size(); ++row) {
        const auto index = heap.newSmallIntegerFromSize(row + 1);
        expect(heap.smallIntegerValue(send(heap, bitmap, "at:", {index})) == expectedRows[row],
               "A steep line must stamp the entire translated brush, including both endpoints");
    }

    const auto origin = point(heap, 0, 0);
    const auto singlePoint = send(heap, heap.findClass("Line").value(), "from:to:withForm:", {origin, origin, brush});
    const auto xorRule = heap.newSmallIntegerFromSize(6);
    send(heap, singlePoint, "displayOn:at:rule:", {destination, origin, xorRule});
    const auto firstIndex = heap.newSmallIntegerFromSize(1);
    expect(heap.smallIntegerValue(send(heap, bitmap, "at:", {firstIndex})) == 0x6000,
           "A zero-length line must stamp its brush exactly once");
}

} // namespace

int main(int argc, char* argv[]) {
    using st80::test::TestCase;
    constexpr std::array cases{
        TestCase{"pointProtocolUsesBothCoordinates", pointProtocolUsesBothCoordinates},
        TestCase{"rectangleProtocolDistinguishesContainmentAndOverlap", rectangleProtocolDistinguishesContainmentAndOverlap},
        TestCase{"linkAndAssociationStoreTheirOwnFields", linkAndAssociationStoreTheirOwnFields},
        TestCase{"messagesConstructIndexedArgumentArrays", messagesConstructIndexedArgumentArrays},
        TestCase{"formsStoreAndCopyWordAlignedPixels", formsStoreAndCopyWordAlignedPixels},
        TestCase{"cursorsAndOpaqueFormsReuseFormStorage", cursorsAndOpaqueFormsReuseFormStorage},
        TestCase{"pathsAndCirclesComputeGeometryInSmalltalk", pathsAndCirclesComputeGeometryInSmalltalk},
        TestCase{"bitBltAppliesEveryMonochromeRuleAndPaintsWithHalftones", bitBltAppliesEveryMonochromeRuleAndPaintsWithHalftones},
        TestCase{"bitBltClipsAndCopiesOverlappingPixels", bitBltClipsAndCopiesOverlappingPixels},
        TestCase{"lineDisplayIsClippedAndIndependentOfEndpointOrder", lineDisplayIsClippedAndIndependentOfEndpointOrder},
        TestCase{"lineDisplayUsesTheBrushOffsetAndStampsDegenerateLinesOnce", lineDisplayUsesTheBrushOffsetAndStampsDegenerateLinesOnce},
    };
    return st80::test::runTests(argc, argv, cases);
}
