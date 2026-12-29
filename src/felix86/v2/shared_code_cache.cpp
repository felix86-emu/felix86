#include <algorithm>
#include <chrono>
#include "biscuit/assembler.hpp"
#include "felix86/common/log.hpp"
#include "felix86/common/qsbr.hpp"
#include "felix86/common/utility.hpp"
#include "felix86/v2/dispatcher.hpp"
#include "felix86/v2/shared_code_cache.hpp"

SharedCodeCache::SharedCodeCache(u64 segment_count) : segment_count(segment_count), segments(std::make_unique<Segment[]>(segment_count)) {
    ASSERT(segment_count >= 2 && segment_count <= GB / segment_size);
    lock_slots = true;
    const u64 size = segment_count * segment_size;
    reserve(size + thunk_area_size, size + thunk_area_size);
    setAreas(mapping_start, mapping_start + thunk_area_size, size);
    for (u64 i = 0; i < segment_count; i++) {
        segments[i].base = getBlockArea() + i * segment_size;
    }
    active = &segments[0];
    Dispatcher::emitDispatcher(getThunkArea(), thunk_area_size, getPointers(), false);
    flushCode((u64)getThunkArea(), (u64)getBlockArea());
}

std::pair<u8*, u8*> SharedCodeCache::Segment::allocate(u32 code_size, u32 metadata_size) {
    u64 old = offsets.load(std::memory_order_relaxed);
    while (true) {
        const u64 code = (u32)old;
        const u64 metadata = old >> 32;
        if (code + code_size + metadata + metadata_size > segment_code_size) {
            return {nullptr, nullptr};
        }
        const u64 next = ((metadata + metadata_size) << 32) | (code + code_size);
        if (offsets.compare_exchange_weak(old, next, std::memory_order_relaxed)) {
            return {base + code, base + segment_code_size - metadata - metadata_size};
        }
    }
}

BlockMetadata* SharedCodeCache::copyBlock(const PublishInfo& info) {
    const u32 code_size = (info.size + block_code_alignment - 1) & ~(block_code_alignment - 1);
    const u32 metadata_size = (BlockMetadata::recordSize(info) + alignof(BlockMetadata) - 1) & ~(alignof(BlockMetadata) - 1);
    ASSERT(code_size + metadata_size <= segment_code_size);
    while (true) {
        Segment* segment = active.load(std::memory_order_acquire);
        auto [code, metadata] = segment->allocate(code_size, metadata_size);
        if (code) {
            return writeBlock(code, code_size, metadata, info);
        }

        // Segment out of space, go to next segment
        const u64 generation = segment->generation.load();
        // Threads need to be marked offline before getting the segment_lock
        // Otherwise two threads could observe the segment as full at the same time
        // and the thread with the lock will wait for the other thread to enter QS,
        // which it will never do because it won't have the lock
        QSBR::mark_offline();
        // Because of this, there's a race window where a segment could be seen as full,
        // and in the time before we enter advanceSegment another thread reclaims it, and then by the time
        // we reach the active segment check it is actually already reclaimed by another thread.
        // This is part of why we need `generation` in segments, the ABA problem mentioned in the header
        advanceSegment(segment, generation);
        QSBR::mark_online();
    }
}

void SharedCodeCache::flushCode(u64 start, u64 end) const {
    flush_icache_global(start, end);
}

void SharedCodeCache::advanceSegment(Segment* full, u64 generation) {
    auto guard = segment_lock.lock();
    if (active.load() != full || full->generation.load() != generation) {
        // Someone raced us...
        return;
    }
    const u64 next_index = (full - segments.get() + 1) % segment_count;
    Segment& next = segments[next_index];
    ASSERT(next.retire_epoch || !next.offsets.load(std::memory_order_relaxed));
    if (next.retire_epoch) {
        reclaimSegment(next);
    }
    next.offsets.store(0, std::memory_order_relaxed);
    active.store(&next, std::memory_order_release);

    // Retire the segment ahead now to give QSBR time
    Segment& ahead = segments[(next_index + 1) % segment_count];
    // The segments ahead in the ring will always be full and thus ahead.offsets will not be zero
    // except for the first time we go around the ring, where every segment is already clear
    if (ahead.offsets.load(std::memory_order_relaxed)) {
        retireSegment(ahead);
    }
}

void SharedCodeCache::retireSegment(Segment& segment) {
    // Mark the segment as retired (generation & 1), remove its blocks from the global
    // lookup table, and unlink any blocks that jump into the segment
    // Threads may continue to run code in this segment, and even enter the segment
    // because the translations still exist in their local address cache, or
    // a thread could be in a spinlock inside the segment.
    // That's what the quiescent states are for, when a thread's local epoch is updated to
    // the global epoch (which is at or past retire_epoch) it will clear its own address cache
    // to ensure there really are no new ways into the segment.
    // When all threads give this guarantee, the segment can be reclaimed.
    segment.generation.fetch_add(1);
    {
        auto slots = slots_lock.lock_write();
        auto hosts = host_pc_lock.lock();
        auto end = host_pc_map.lower_bound((u64)segment.base + segment_size);
        for (auto it = host_pc_map.lower_bound((u64)segment.base); it != end; ++it) {
            clearSlotLocked(it->second);
        }
    }
    unlinkIncoming(segment);
    segment.retire_epoch = QSBR::increment_global_epoch();
}

void SharedCodeCache::reclaimSegment(Segment& segment) {
    ASSERT(segment.retire_epoch);
    u32 pokes = 0;
    u64 wait_ns = 0;
    if (!QSBR::is_all_past_epoch(segment.retire_epoch)) {
        using namespace std::chrono;
        const bool measure = g_config.print_qsbr && !g_config.quiet;
        const auto start = measure ? steady_clock::now() : steady_clock::time_point{};
        pokes = QSBR::wait_all_past_epoch(segment.retire_epoch);
        if (measure) {
            wait_ns = duration_cast<nanoseconds>(steady_clock::now() - start).count();
        }
    }
    QSBRLOG("segment=%td epoch=%lu pokes=%u wait_ns=%lu", &segment - segments.get(), segment.retire_epoch, pokes, wait_ns);
    forgetSegmentCode(segment);
    dropOutgoing(segment);
    segment.retire_epoch = 0;
    segment.generation.fetch_add(1);
}

u64 SharedCodeCache::codeGeneration(u64 pc) const {
    return isInUsedArea(pc) ? segmentOf((void*)pc).generation.load() : 0;
}

u8* SharedCodeCache::linkDestination(u8* site, u8* code) {
    if (IsValidJTypeImm(code - (site + sizeof(u32)))) {
        return code;
    }
    Segment& segment = segmentOf(site);
    auto& trampolines = segment.trampolines;
    auto it = trampolines.find(code);
    if (it != trampolines.end()) {
        return it->second;
    }
    if (trampolines.size() == trampoline_area_size / trampoline_size) {
        return nullptr;
    }
    u8* trampoline = segment.base + segment_code_size + trampolines.size() * trampoline_size;
    const i64 far = code - trampoline;
    ASSERT(IsValid2GBImm(far));
    const i32 hi20 = ((u32(far) + 0x800) >> 12) & 0xFFFFF;
    const i32 lo12 = i32(u32(far) << 20) >> 20;
    biscuit::Assembler as(trampoline, trampoline_size);
    as.AUIPC(biscuit::t6, hi20);
    as.JALR(biscuit::x0, lo12, biscuit::t6);
    flushCode((u64)trampoline, (u64)trampoline + trampoline_size);
    trampolines.emplace(code, trampoline);
    return trampoline;
}

void SharedCodeCache::setLinkLocked(LinkRecord& record, bool defer_flush) {
    BlockMetadata* block = getPublishedBlock(record.target);
    u8* code = block ? getBlockCode(block) : nullptr;
    if (code && isRetiring(segmentOf(code).generation.load())) {
        code = nullptr;
    }
    u8* destination = code ? linkDestination(record.site, code) : nullptr;
    u8* jump = record.site + sizeof(u32);
    u32 instruction = record.unlink_instruction;
    if (destination) {
        biscuit::Assembler as((u8*)&instruction, sizeof(instruction));
        as.JAL(biscuit::GPR((record.unlink_instruction >> 7) & 31), destination - jump);
        if (&segmentOf(record.site) != &segmentOf(code)) {
            segmentOf(code).incoming.insert(&record);
        }
    } else {
        auto& pending = pending_sites[record.target];
        ASSERT(pending.size() < UINT32_MAX);
        record.pending_index = (u32)pending.size();
        pending.push_back(&record);
    }
    const bool was_linked = record.linked_target != nullptr;
    record.linked_target = destination ? code : nullptr;
    if (destination || was_linked) {
        __atomic_store_n((u32*)jump, instruction, __ATOMIC_RELAXED);
        if (was_linked && !defer_flush) {
            // Flushing is expensive, do it only if it was a link. A stale unlinked jump just
            // goes back to the dispatcher, but a stale link could reach reclaimed code
            flushCode((u64)jump, (u64)jump + sizeof(u32));
        }
    }
}

void SharedCodeCache::linkSites(u8* code, u64 size, const std::vector<LinkSite>& sites) {
    auto guard = links_lock.lock();
    auto& outgoing = segmentOf(code).outgoing;
    for (const LinkSite& site : sites) {
        ASSERT(site.offset + 2 * sizeof(u32) <= size);
        u8* location = code + site.offset;
        ASSERT(((u64)location & 3) == 0);
        u8* caller = site.return_hint ? location - sizeof(u32) : location + 2 * sizeof(u32);
        auto [it, inserted] = outgoing.emplace(caller, LinkRecord{location, nullptr, site.target, *(u32*)(location + sizeof(u32))});
        ASSERT(inserted);
        setLinkLocked(it->second);
    }
}

void SharedCodeCache::linkPendingSites(TaggedAddress address, const BlockMetadata* block) {
    auto guard = links_lock.lock();
    auto it = pending_sites.find(address);
    if (it == pending_sites.end() || getPublishedBlock(address) != block) {
        return;
    }
    auto pending = std::move(it->second);
    pending_sites.erase(it);
    for (LinkRecord* record : pending) {
        setLinkLocked(*record);
    }
}

void SharedCodeCache::relinkInvalidatedSite(u8* caller, u8* invalid_code) {
    auto guard = links_lock.lock();
    auto& outgoing = segmentOf(caller).outgoing;
    auto it = outgoing.find(caller);
    if (it == outgoing.end() || it->second.linked_target != invalid_code) {
        return;
    }
    LinkRecord& record = it->second;
    segmentOf(invalid_code).incoming.erase(&record);
    setLinkLocked(record);
}

void SharedCodeCache::unlinkIncoming(Segment& segment) {
    auto guard = links_lock.lock();
    u64 start = UINT64_MAX;
    u64 end = 0;
    for (LinkRecord* record : segment.incoming) {
        setLinkLocked(*record, true);
        start = std::min(start, (u64)record->site);
        end = std::max(end, (u64)record->site + 2 * sizeof(u32));
    }
    if (end) {
        flushCode(start, end);
    }
    segment.incoming.clear();
}

void SharedCodeCache::dropOutgoing(Segment& segment) {
    // Remove incoming links in other segments (pending or not)
    // as the segment is about to be reclaimed and the outgoing links are not valid
    auto guard = links_lock.lock();
    for (auto& [caller, record] : segment.outgoing) {
        if (record.linked_target) {
            segmentOf(record.linked_target).incoming.erase(&record);
        } else {
            auto it = pending_sites.find(record.target);
            ASSERT(it != pending_sites.end());
            auto& pending = it->second;
            ASSERT(record.pending_index < pending.size() && pending[record.pending_index] == &record);
            pending[record.pending_index] = pending.back();
            pending.back()->pending_index = record.pending_index;
            pending.pop_back();
            if (pending.empty()) {
                pending_sites.erase(it);
            }
        }
    }
    segment.outgoing.clear();
    segment.trampolines.clear();
}

void SharedCodeCache::forgetSegmentCode(Segment& segment) {
    auto pages = page_map_lock.lock();
    auto hosts = host_pc_lock.lock();
    auto begin = host_pc_map.lower_bound((u64)segment.base);
    auto end = host_pc_map.lower_bound((u64)segment.base + segment_size);
    for (auto it = begin; it != end; ++it) {
        removeBlockFromPagesLocked(it->second);
    }
    host_pc_map.erase(begin, end);
}

void SharedCodeCache::clear() {
    UNREACHABLE();
}
