#pragma once

#include <atomic>
#include <memory>
#include <unordered_set>
#include <vector>
#include "felix86/v2/code_cache.hpp"

struct SharedCodeCache final : CodeCache {
    static constexpr u64 segment_size = MB;
    static constexpr u64 trampoline_area_size = segment_size / 16;
    static constexpr u64 segment_code_size = segment_size - trampoline_area_size;
    static constexpr u64 trampoline_size = 2 * sizeof(u32);
    static_assert(segment_size <= MB);

    explicit SharedCodeCache(u64 segment_count = 256 * MB / segment_size);

    BlockMetadata* copyBlock(const PublishInfo& info) override;
    void clear() override;
    void linkSites(u8* code, u64 size, const std::vector<LinkSite>& sites);
    void linkPendingSites(TaggedAddress address, const BlockMetadata* block);
    void relinkInvalidatedSite(u8* caller, u8* invalid_code);
    u64 codeGeneration(u64 pc) const override;

    bool isInUsedArea(u64 pc) const override {
        return pc >= (u64)getBlockArea() && pc < (u64)getBlockArea() + getBlockAreaSize();
    }

    bool usesQSBR() const override {
        return true;
    }

    void flushCode(u64 start, u64 end) const override;

    void lockSegmentsBeforeFork() {
        segment_lock.lock_before_fork();
    }

    void unlockSegmentsAfterFork() {
        segment_lock.unlock_after_fork();
    }

private:
    struct LinkRecord {
        u8* site;
        u8* linked_target;
        TaggedAddress target;
        u32 unlink_instruction;
        u32 pending_index{};
    };

    static_assert(sizeof(LinkRecord) == 32);

    // Segment structure is as such
    // ┌──────────────────────────────────────┬─────────────┐
    // │ code ─────►    ...    ◄─────metadata │ trampolines │
    // └──────────────────────────────────────┴─────────────┘
    // Where the whole segment is 1MiB long. This way any part
    // of the code can jump into the trampolines, which contain
    // far jumps. The code itself contains J instructions to those trampolines
    // so it can reach them and atomically patch them
    // Code and metadata are part of the segment, such that if a segment is reclaimed
    // all of its metadata goes with it
    struct Segment {
        std::pair<u8*, u8*> allocate(u32 code_size, u32 metadata_size);

        u8* base{};

        // The 32-bit code and metadata offsets, packed into a single atomic u64
        // so that multiple threads can allocate spots at once
        alignas(64) std::atomic<u64> offsets{};
        // We need this because no single lock spans allocation through publication
        // If a thread allocates code, but before it has the chance to publish it the segment
        // gets retired, it should know that and choose not to publish the code.
        // The LSB is used to mark retirement. We also need the generation counter to avoid
        // an ABA race in copyBlock
        std::atomic<u64> generation{};
        // The global epoch that threads must reach (or be offline) before the segment can be reclaimed
        u64 retire_epoch{};
        // We need to keep track of all places in other segments that link into this segment and undo the links
        // before reclaiming the segment. Otherwise they would jump into dead code
        std::unordered_set<LinkRecord*> incoming;
        // The way unlinking works is that when a block gets invalidated, we don't immediately
        // invalidate all its callers. Instead, we replace its first instruction with a thunk
        // that unlinks the caller. When a segment is reclaimed those links no longer exist,
        // so we need something that can remove them from the `incoming` set of other segments
        // and that's part of what this is for
        std::unordered_map<u8*, LinkRecord> outgoing;
        // Match host target address to host trampoline address that jumps to that host target address
        // The need of trampolines (in the segment storage as seen in the diagram above) is
        // that RISC-V can only reach +-1MiB with single-instruction jumps, and we want
        // those jumps to be atomically safe to patch while other threads are running the code (because of relinking)
        std::unordered_map<u8*, u8*> trampolines;
    };

    Segment& segmentOf(const void* pointer) const {
        return segments[((u64)pointer - (u64)getBlockArea()) / segment_size];
    }

    void setLinkLocked(LinkRecord& record, bool defer_flush = false);
    u8* linkDestination(u8* site, u8* code);
    void unlinkIncoming(Segment& segment);
    void dropOutgoing(Segment& segment);
    void advanceSegment(Segment* full, u64 generation);
    void retireSegment(Segment& segment);
    void reclaimSegment(Segment& segment);
    void forgetSegmentCode(Segment& segment);

    const u64 segment_count;
    std::unique_ptr<Segment[]> segments;
    std::atomic<Segment*> active{};
    Semaphore segment_lock;
    std::unordered_map<TaggedAddress, std::vector<LinkRecord*>> pending_sites;
};
