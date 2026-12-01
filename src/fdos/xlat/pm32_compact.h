/* Bounded local compaction of a sorted, non-overlapping PM32 arena.
 * Independent of cache representation, usable by the host tests. */
#ifndef FDOS_PM32_COMPACT_H
#define FDOS_PM32_COMPACT_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t free_bytes, following_bytes; /* zero following bytes at end */
} pm32_gap_t;
typedef pm32_gap_t (*pm32_gap_fn)(const void *context,unsigned n,unsigned i);
typedef struct { unsigned left,right; uint32_t moved; } pm32_compact_plan_t;

/* Gap i is immediately before region i (gap n is the tail). A window
 * [left,right] of gaps can supply their sum as contiguous space by moving
 * regions [left,right) left. Find the minimum moved bytes over all such
 * windows. Each gap enters/leaves the sliding window at most once, O(n).
 * Caller supplies a positive need and an aligned, bounded arena layout. */
static inline bool pm32_compact_plan(unsigned n,uint32_t need,uint32_t limit,
                                     const void *context,pm32_gap_fn gap,
                                     pm32_compact_plan_t *out)
{
    unsigned left=0;
    uint32_t free_bytes=0,moved=0,previous_size=0;
    bool found=false;
    for(unsigned right=0;right<=n;right++) {
        const pm32_gap_t g=gap(context,n,right);
        free_bytes+=g.free_bytes;
        if(right>left) moved+=previous_size;
        previous_size=g.following_bytes;
        while(left<=right && free_bytes>=need) {
            if(moved<=limit && (!found || moved<out->moved ||
               (moved==out->moved && right-left<out->right-out->left))) {
                *out=(pm32_compact_plan_t){left,right,moved};
                found=true;
                if(!moved) return true;
            }
            const pm32_gap_t first=gap(context,n,left);
            free_bytes-=first.free_bytes;
            if(left<right) moved-=first.following_bytes;
            ++left;
        }
    }
    return found;
}

/* Forward copy for an aligned, possibly overlapping move to a lower
 * address. Read each full group before storing it, never call memcpy on
 * overlapping ranges. No large scratch buffer on the native stack. */
static inline void pm32_move_down(uint8_t *dst,const uint8_t *src,uint32_t n)
{
    dst=__builtin_assume_aligned(dst,4);
    src=__builtin_assume_aligned(src,4);
    while(n>=16u) {
        uint32_t words[4];
        __builtin_memcpy(words,src,16u);
        __builtin_memcpy(dst,words,16u);
        src+=16u; dst+=16u; n-=16u;
    }
    while(n) {
        uint32_t word;
        __builtin_memcpy(&word,src,4u);
        __builtin_memcpy(dst,&word,4u);
        src+=4u; dst+=4u; n-=4u;
    }
}
#endif
