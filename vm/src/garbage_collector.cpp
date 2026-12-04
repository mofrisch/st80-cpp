#include "heap.hpp"

#include <cassert>

namespace st80 {

Heap::RootScope::RootScope(Heap& heap, const void* owner, void (*visit)(const void*, const RootVisitor&)) noexcept
    : heap_(heap), previous_(heap.activeRoots_), owner_(owner), visit_(visit) {
    heap_.activeRoots_ = this;
}

Heap::RootScope::~RootScope() {
    assert(heap_.activeRoots_ == this);
    heap_.activeRoots_ = previous_;
}

void Heap::collectIfNeeded() {
    if (collectionThreshold_ != 0 && allocatedBytes_ >= collectionThreshold_) {
        static_cast<void>(collect());
    }
}

Heap::CollectionStats Heap::collect(std::span<const Oop> roots) {
    std::vector<bool> marked(objects_.size());
    std::vector<Oop> pending;
    const auto mark = [&](Oop object) {
        if (findBlock(object) && !marked[object.index_ - 1]) {
            pending.push_back(object);
            marked[object.index_ - 1] = true;
        }
    };

    for (const auto root : roots) {
        mark(root);
    }
    const RootVisitor visitRoot{mark};
    for (auto* scope = activeRoots_; scope != nullptr; scope = scope->previous_) {
        scope->visit_(scope->owner_, visitRoot);
    }
    if (specialObjects_) {
        const auto& special = *specialObjects_;
        mark(special.smallIntegerClass);
        mark(special.nilObject);
        mark(special.trueObject);
        mark(special.falseObject);
        mark(special.invalidExpression);
        mark(special.systemDictionary);
        for (const auto constant : special.smallIntegerConstants) {
            mark(constant);
        }
        for (const auto character : special.characters) {
            mark(character);
        }
    }
    // The native name tables keep registered classes and interned Symbols alive.
    for (const auto& entry : namedClasses_) {
        mark(entry.second);
    }
    for (const auto& entry : internedSymbols_) {
        mark(entry.second);
    }

    while (!pending.empty()) {
        const auto object = pending.back();
        pending.pop_back();
        auto* storage = objects_[object.index_ - 1].get();
        const auto& metadata = header(storage);
        mark(metadata.klass);
        mark(metadata.superclass);
        for (const auto reference : slots(storage)) {
            mark(reference);
        }
        // The native method table supplies the dispatch edges for reachable owners.
        if (isPointerFieldFormat(metadata.format)) {
            for (auto method = methods_.lower_bound({object.index_, 0});
                 method != methods_.end() && method->first.first == object.index_; ++method) {
                mark(Oop{method->first.second});
                mark(method->second.method);
            }
        }
    }

    std::erase_if(methods_, [&](const auto& entry) { return !marked[entry.first.first - 1]; });
    std::erase_if(classLayouts_, [&](const auto& entry) { return !marked[entry.first - 1]; });

    CollectionStats stats;
    for (std::size_t index = 0; index < objects_.size(); ++index) {
        auto& storage = objects_[index];
        if (marked[index] || !storage) {
            continue;
        }
        ++stats.reclaimedObjects;
        stats.reclaimedBytes += blockSize(header(storage.get()));
        if (const auto buffer = byteBuffers_.find(index + 1); buffer != byteBuffers_.end()) {
            stats.reclaimedBytes += buffer->second.size();
            byteBuffers_.erase(buffer);
        }
        // Leave the handle empty so stale Oops cannot refer to a different object.
        storage.reset();
    }
    allocatedBytes_ = 0;
    ++collectionCount_;
    return stats;
}

} // namespace st80
